"""What every setup step shares: folders, messages, running programs, resuming.

Each step is a module with

    run(ctx)        do the work, or return at once when it is already done

and talks to the player only through ctx. Rules for a step:

  * Write only under ctx.work, or the final files under ctx.root it is responsible for.
    The player's package, licence and firmware file are only ever read.
  * Build in a temporary name and rename when complete, then ctx.mark(...), so a step
    that was stopped half way starts again cleanly.
  * Raise SetupError with a sentence the player can act on. Anything else is a bug and
    is reported with the log's place.
  * Never print or log keys or the licence's contents.
"""
import ctypes
import hashlib
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from ctypes import wintypes

# Exit codes for launchers. recomplauncher.json lists the same ones.
OK, BAD_FILES, BAD_PC, NO_NETWORK, FAILED, CANCELLED = 0, 2, 3, 4, 5, 130

BELOW_NORMAL = 0x00004000
NO_WINDOW = 0x08000000


class SetupError(Exception):
    """A problem the player can read. `detail` goes to the log only."""

    def __init__(self, message, code=FAILED, detail=""):
        super().__init__(message)
        self.message, self.code, self.detail = message, code, detail


class Cancelled(Exception):
    pass


class _Job:
    """A Windows job: when it closes, the program in it and all its children end."""

    class _Basic(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("flags", wintypes.DWORD),
                    ("c", ctypes.c_size_t), ("d", ctypes.c_size_t), ("e", wintypes.DWORD),
                    ("f", ctypes.c_size_t), ("g", wintypes.DWORD), ("h", wintypes.DWORD)]

    class _Extended(ctypes.Structure):
        pass

    def __init__(self, process):
        k = self.k = ctypes.WinDLL("kernel32", use_last_error=True)
        k.CreateJobObjectW.restype = wintypes.HANDLE
        k.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        k.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
        k.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        k.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
        k.CloseHandle.argtypes = [wintypes.HANDLE]
        self.h = k.CreateJobObjectW(None, None)
        info = self._Extended()
        info.basic.flags = 0x2000                       # kill on close
        k.SetInformationJobObject(self.h, 9, ctypes.byref(info), ctypes.sizeof(info))
        k.AssignProcessToJobObject(self.h, int(process._handle))

    def end(self):
        self.k.TerminateJobObject(self.h, 1)

    def close(self):
        if self.h:
            self.k.CloseHandle(self.h)
            self.h = None


_Job._Extended._fields_ = [("basic", _Job._Basic), ("io", ctypes.c_uint64 * 6),
                           ("m", ctypes.c_size_t * 4)]


def sha256(path, progress=None):
    h, done, size = hashlib.sha256(), 0, os.path.getsize(path)
    with open(path, "rb") as f:
        while True:
            b = f.read(8 << 20)
            if not b:
                return h.hexdigest()
            h.update(b)
            done += len(b)
            if progress:
                progress(done / max(size, 1))


class Ctx:
    """One run of setup.

    root    the install folder: Sly4Recomp.exe, libsre_image.bin, game, saves go here
    src     the folder with port, ps3recomp, third_party and setup (usually the same)
    work    root/setup-work: everything setup makes on the way; tools and stages below it
    pkg, rap, pup    the player's own files (any of them can be None if its step is done)
    jobs    how many programs to run at once
    """

    def __init__(self, root, src=None, pkg=None, rap=None, pup=None, jobs=None, emit=None):
        self.src = os.path.abspath(src or os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
        self.root = os.path.abspath(root)
        self.work = os.path.join(self.root, "setup-work")
        self.tools = os.path.join(self.work, "tools")
        self.logs = os.path.join(self.work, "logs")
        self.pkg, self.rap, self.pup = pkg, rap, pup
        self.jobs = jobs or default_jobs()
        self.py = sys.executable
        self._emit = emit or (lambda event: None)
        self._stop = threading.Event()
        self._last = 0.0
        self.step = ""
        for d in (self.work, self.tools, self.logs):
            os.makedirs(d, exist_ok=True)
        self._state_file = os.path.join(self.work, "state.json")

    # messages -------------------------------------------------------------
    def say(self, text):
        """One line for the player: what is happening now."""
        self.log(text)
        self._emit({"type": "message", "step": self.step, "text": text})

    def progress(self, fraction, text=None):
        """How far this step is, 0 to 1. Cheap to call often. Also notices Cancel."""
        self.check()
        now = time.monotonic()
        if fraction < 1 and now - self._last < 0.1:
            return
        self._last = now
        self._emit({"type": "progress", "step": self.step, "fraction": max(0.0, min(1.0, fraction)),
                    "text": text or ""})

    def log(self, text):
        text = str(text).replace(os.path.expanduser("~"), "~")      # logs get shared: no user name
        with open(os.path.join(self.logs, "setup.log"), "a", encoding="utf-8") as f:
            f.write(time.strftime("%Y-%m-%d %H:%M:%S ") + f"[{self.step}] {text}\n")

    # cancel ---------------------------------------------------------------
    def cancel(self):
        self._stop.set()

    def check(self):
        if self._stop.is_set():
            raise Cancelled()

    # programs -------------------------------------------------------------
    def run(self, cmd, log, cwd=None, env=None, line=None, ok=(0,), timeout=None):
        """Run a program below normal priority with no window and no keyboard.

        All its output goes to logs/<log>; line(text) sees each line as it comes.
        Cancel and the timeout end it with all its children. Returns the exit code;
        a code not in `ok` raises SetupError (ok=None accepts any).
        """
        self.check()
        path = os.path.join(self.logs, log)
        with open(path, "ab") as out:
            p = subprocess.Popen([str(c) for c in cmd], cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 creationflags=BELOW_NORMAL | NO_WINDOW)
            job = _Job(p)
            timed_out = []

            def watch():
                end = time.monotonic() + timeout if timeout else None
                while p.poll() is None:
                    if self._stop.wait(0.2):
                        return job.end()
                    if end and time.monotonic() > end:
                        timed_out.append(1)
                        return job.end()

            t = threading.Thread(target=watch, daemon=True)
            t.start()
            failure = None
            try:
                for raw in p.stdout:
                    out.write(raw)
                    if line:
                        line(raw.decode("utf-8", "replace").rstrip())
            except BaseException as e:
                failure = e
                job.end()
            p.wait()
            t.join()
            job.close()
        if failure:
            raise failure
        self.check()
        name = os.path.basename(str(cmd[0]))
        if timed_out:
            raise SetupError(f"{name} took too long and was stopped. The log is {path}")
        if ok is not None and p.returncode not in ok:
            raise SetupError(f"{name} stopped with an error (code {p.returncode}). The log is {path}")
        return p.returncode

    # resuming -------------------------------------------------------------
    def _state(self):
        try:
            with open(self._state_file, encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):
            return {}

    def done(self, name, key):
        """True when `name` finished before with the same key and its files are still there
        with the sizes they had. key: any JSON value that changes when the inputs do."""
        s = self._state().get(name)
        if not s or s["key"] != json.loads(json.dumps(key)):
            return False
        return all(os.path.exists(p) and (size < 0 or os.path.getsize(p) == size)
                   for p, size in ((os.path.join(self.root, r), n) for r, n in s["files"]))

    def mark(self, name, key, files):
        """Remember that `name` is finished. files: what must still be there next time."""
        s = self._state()
        s[name] = {"key": key, "files": [[os.path.relpath(p, self.root),
                                          -1 if os.path.isdir(p) else os.path.getsize(p)] for p in files]}
        tmp = self._state_file + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(s, f, indent=1)
        os.replace(tmp, self._state_file)

    def need_space(self, gigabytes, what):
        free = shutil.disk_usage(self.root).free / 1e9
        if free < gigabytes:
            raise SetupError(f"{what} needs {gigabytes:.0f} GB of free space on drive {self.root[:2]}, "
                             f"and it has {free:.0f} GB. Free some space and start setup again; "
                             "it carries on from here.", BAD_PC)


class _Memory(ctypes.Structure):
    _fields_ = [("n", wintypes.DWORD), ("load", wintypes.DWORD)] + \
               [(x, ctypes.c_uint64) for x in ("total", "free", "pt", "pf", "vt", "vf", "ve")]


def memory_gb():
    """(total, free) memory in GB."""
    m = _Memory()
    m.n = ctypes.sizeof(m)
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
    return m.total / 1e9, m.free / 1e9


def default_jobs():
    """Leave the PC usable, and give each job about 2.5 GB of the memory that is free now."""
    cpus = os.cpu_count() or 4
    return max(1, min(cpus * 3 // 4, int(memory_gb()[1] / 2.5)))
