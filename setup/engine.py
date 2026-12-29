"""Setup from start to finish: the steps in order, resume, progress, exit codes.

The window (setup_window.py) makes a Setup and runs it in a thread. A launcher runs

    engine.py --prepare --game=<pkg> --rap=<rap> --firmware=<PS3UPDAT.PUP>
              [--root=<dir>] [--jobs=N] [--accept-build-tools-licence]
              [--json | --progress-lines] [--keep-work]

With --json every line on stdout is one object: type "message", "progress", "error" or "done".
"progress" has the step's own `fraction`, the whole setup's `overall` and `left` (text).
With --progress-lines progress is "progress <0 to 1> <text>", the form RecompLauncher reads.
The exit codes are the ones in common.py.
"""
import argparse
import errno
import json
import math
import msvcrt
import os
import shutil
import signal
import stat
import sys
import threading
import time
import traceback
import types
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)                    # python -I leaves it out

from common import BAD_FILES, BAD_PC, CANCELLED, FAILED, NO_NETWORK, OK, Cancelled, Ctx, SetupError, sha256

# Rough minutes on a mid-range PC: they weigh the progress bar and give the first time estimate.
MINUTES_CHECK, MINUTES_TOOLS, MINUTES_GAME, MINUTES_TRANSLATE, MINUTES_BUILD, MINUTES_TIDY = 0.2, 6, 3, 3, 12, 0.3

STEPS = (("check", "Checking your PC and files", MINUTES_CHECK),
         ("tools", "Getting the build tools", MINUTES_TOOLS),
         ("game", "Unpacking your game", MINUTES_GAME),
         ("translate", "Translating the game's code", MINUTES_TRANSLATE),
         ("build", "Building the game", MINUTES_BUILD),
         ("tidy", "Tidying up", MINUTES_TIDY))

# name in ctx, name for the player, command line option
FILES = (("pkg", "game file (.pkg)", "game"),
         ("rap", "licence file (.rap)", "rap"),
         ("pup", "firmware file (PS3UPDAT.PUP)", "firmware"))

GAME_MARK, INSTALLED_MARK = "engine.game", "engine.installed"
MARK_KEY = 1
EXE, IMAGE = "Sly4Recomp.exe", "libsre_image.bin"

# What tidying leaves in setup-work. python stays because the window runs from it and Setup.cmd needs it
# to show Play without downloading it again; elf and fw are small and save unpacking the game again.
KEEP = {"logs", "state.json", "inputs.json", "lock", "elf", "fw", "python"}


def load_steps():
    import importlib
    return types.SimpleNamespace(**{n: importlib.import_module(n)
                                    for n in ("checks", "fetch_tools", "game_files", "translate", "build")})


def default_root():
    return os.path.dirname(HERE)


def root_problem(root, explicit):
    """Why setup must not use this folder, or None."""
    if not explicit and os.path.exists(os.path.join(root, ".git")):
        return ("This folder is a source checkout (it has .git), so setup will not write into it. "
                "Use a copy from the zip, or name the folder with --root.")
    return None


# what is already there ----------------------------------------------------------
def _read_json(path):
    try:
        with open(path, encoding="utf-8") as f:
            value = json.load(f)
        return value if isinstance(value, dict) else {}
    except (OSError, ValueError):
        return {}


def _done(root, name, key=MARK_KEY):
    # Ctx makes folders, so only ask it once setup has been here.
    if not os.path.exists(os.path.join(root, "setup-work", "state.json")):
        return False
    return Ctx(root, jobs=1).done(name, key)


def version_key():
    """Changes with every zip, so a newer one unpacked over an installed game gets built."""
    try:
        return sha256(os.path.join(os.path.dirname(HERE), "MANIFEST.json"))
    except OSError:
        return MARK_KEY                         # a source checkout has no list of files


def is_installed(root):
    return _done(root, INSTALLED_MARK, version_key())


def is_update(root):
    """Built before, but from another version of the zip."""
    return not is_installed(root) and not needs_files(root) and os.path.isfile(os.path.join(root, EXE))


def needs_files(root):
    """False once the game is unpacked: the player's three files are not needed again."""
    return not _done(root, GAME_MARK)


def remembered(root):
    """Where the player's files were last time."""
    saved = _read_json(os.path.join(root, "setup-work", "inputs.json"))
    return {k: saved[k] for k, _, _ in FILES if isinstance(saved.get(k), str)}


def _files_in(*folders):
    return [os.path.join(d, n) for folder in folders for d, _, names in os.walk(folder) for n in names]


# one at a time ------------------------------------------------------------------
class Lock:
    """Held through an open file, so Windows lets go of it even after a crash."""

    def __init__(self, work):
        self.path = os.path.join(work, "lock")
        self.f = None

    def __enter__(self):
        self.f = open(self.path, "a+b")
        try:
            self.f.seek(0)
            msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            self.f.close()
            raise SetupError("Setup is already running for this folder. Use that window, "
                             "or close it and start again.") from None
        return self

    def __exit__(self, *exc):
        self.f.seek(0)
        msvcrt.locking(self.f.fileno(), msvcrt.LK_UNLCK, 1)
        self.f.close()


# tidy up ------------------------------------------------------------------------
def _long(path):
    """Build trees can pass Windows' 260 character limit."""
    path = os.path.abspath(path)
    if path.startswith("\\\\"):
        return path if path.startswith("\\\\?\\") else "\\\\?\\UNC\\" + path[2:]
    return "\\\\?\\" + path


def _retry_writable(function, path, _error):
    os.chmod(path, stat.S_IWRITE)
    function(path)


def _remove(path):
    # A link or junction is removed itself; what it points at is someone else's.
    if os.path.islink(path) or os.path.isjunction(path):
        try:
            os.rmdir(path)
        except OSError:
            os.remove(path)
    elif os.path.isdir(path):
        shutil.rmtree(path, onexc=_retry_writable)
    else:
        os.chmod(path, stat.S_IWRITE)
        os.remove(path)


def tidy(ctx):
    """Delete setup-work's big parts. Returns the names that could not be deleted."""
    left = []
    names = os.listdir(ctx.work)
    for i, name in enumerate(names):
        if name.lower() not in KEEP:
            try:
                _remove(_long(os.path.join(ctx.work, name)))
            except OSError as e:
                left.append(name)
                ctx.log(f"could not delete {name}: {e}")
        ctx.progress((i + 1) / len(names))
    return left


# time ---------------------------------------------------------------------------
def time_text(seconds):
    if seconds < 60:
        return "Less than a minute left"
    minutes = math.ceil(seconds / 60)
    hours, minutes = divmod(minutes, 60)
    parts = [f"{hours} hour{'s' if hours > 1 else ''}"] if hours else []
    if minutes:
        parts.append(f"{minutes} minute{'s' if minutes > 1 else ''}")
    return f"About {' '.join(parts)} left"


class Estimate:
    """Overall progress from the steps' weights; time left from how fast this PC has been so far."""

    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.weights = {name: minutes for name, _, minutes in STEPS}
        self.finished = set()
        self.current, self.started, self.fraction = None, 0.0, 0.0
        self.guessed = self.real = 0.0
        self.high = 0.0

    def begin(self, name):
        self.current, self.started, self.fraction = name, self.clock(), 0.0

    def update(self, fraction):
        self.fraction = fraction

    def end(self):
        took = self.clock() - self.started
        if took > 5:                            # quicker than that was already done: says nothing about speed
            self.real += took
            self.guessed += self.weights[self.current] * 60
        self.finished.add(self.current)
        self.current = None

    def read(self):
        """(overall 0 to 1, text)"""
        # The window reads while the setup's thread moves on: take one copy of what changes.
        current, finished = self.current, set(self.finished)
        total = sum(self.weights.values())
        done = sum(self.weights[n] for n in finished)
        pace = self.real / self.guessed if self.guessed else 1.0
        later = sum(w for n, w in self.weights.items() if n not in finished and n != current)
        seconds = later * 60 * pace
        if current and current not in finished:
            weight, f, elapsed = self.weights[current], self.fraction, self.clock() - self.started
            done += weight * f
            here = weight * 60 * pace * (1 - f)
            if f > 0.03 and elapsed > 15:
                trust = min(1.0, f * 3)
                here = trust * elapsed * (1 - f) / f + (1 - trust) * here
            seconds += here
        self.high = max(self.high, min(1.0, done / total))
        return self.high, time_text(seconds)


# the run ------------------------------------------------------------------------
class Setup:
    def __init__(self, root=None, pkg=None, rap=None, pup=None, jobs=None, emit=None, steps=None,
                 accept_licence=False, keep_work=False, again=False, explicit_root=None):
        self.explicit = root is not None if explicit_root is None else explicit_root
        self.root = os.path.abspath(root or default_root())
        self.given = {"pkg": pkg, "rap": rap, "pup": pup}
        self.jobs, self.steps = jobs, steps
        self.emit = emit or (lambda event: None)
        self.accept_licence, self.keep_work, self.again = accept_licence, keep_work, again
        self.ctx = None
        self.log_path = None
        self._stop = threading.Event()
        self._estimate = Estimate()
        self._label = ""
        self._wrong = None

    def cancel(self):
        self._stop.set()

    def estimate(self):
        return self._estimate.read()

    def run(self):
        """Never raises: the outcome is the exit code, and a "done" or "error" event."""
        try:
            self._run()
        except SetupError as e:
            return self._fail(e.message, e.code, e.detail)
        except (Cancelled, KeyboardInterrupt):
            return self._fail("Setup was stopped. Start it again to carry on.", CANCELLED)
        except Exception as e:                  # anything else is a bug, or the PC saying no
            detail = traceback.format_exc()
            if isinstance(e, OSError) and (e.errno == errno.ENOSPC or getattr(e, "winerror", None) == 112):
                return self._fail("The drive is full. Free some space and start setup again; "
                                  "it carries on from here.", BAD_PC, detail)
            if isinstance(e, (urllib.error.URLError, ConnectionError, TimeoutError)):
                return self._fail("A download failed. Check your internet connection and start setup "
                                  "again; it carries on from here.", NO_NETWORK, detail)
            doing = f' while {self._label[0].lower()}{self._label[1:]}' if self._label else ""
            return self._fail(f"Something went wrong{doing}. Start setup again; it carries on from here. "
                              "If it happens again, the log has the details.", FAILED, detail)
        return OK

    def _fail(self, message, code, detail=""):
        if self.ctx and self.log_path:
            try:
                self.ctx.log(f"stopped ({code}): {message}\n{detail}".rstrip())
            except OSError:
                pass
        event = {"type": "error", "code": code, "message": message, "log": self.log_path}
        if self._wrong:
            event["input"] = next(option for k, _, option in FILES if k == self._wrong)
        self.emit(event)
        return code

    def _forward(self, event):
        if event["type"] == "progress":
            self._estimate.update(event["fraction"])
            overall, left = self._estimate.read()
            names, step = [n for n, _, _ in STEPS], self._estimate.current
            event = dict(event, step=step, overall=round(overall, 4), left=left, label=self._label,
                         number=names.index(step) + 1, of=len(names))
        self.emit(event)

    def _run(self):
        problem = root_problem(self.root, self.explicit)
        if problem:
            raise SetupError(problem)
        try:
            ctx = Ctx(self.root, jobs=self.jobs, emit=self._forward)
            lock = Lock(ctx.work)
            lock.__enter__()
        except PermissionError:
            raise SetupError("Setup cannot write in this folder. Move the whole folder somewhere of your "
                             "own, like Documents, and start again.", BAD_PC) from None
        try:
            ctx._stop = self._stop              # Cancel may come before there is a ctx
            if os.path.basename(ctx.py).lower() == "pythonw.exe":
                ctx.py = os.path.join(os.path.dirname(ctx.py), "python.exe")
            self.ctx, self.log_path = ctx, os.path.join(ctx.logs, "setup.log")
            self._steps(ctx)
        finally:
            lock.__exit__()

    def _step(self, ctx, name, work):
        ctx.check()
        self._label = next(label for n, label, _ in STEPS if n == name)
        ctx.step = name
        self._estimate.begin(name)
        ctx._last = 0.0
        ctx.say(self._label)
        ctx.progress(0)
        work()
        ctx._last = 0.0
        ctx.progress(1)
        self._estimate.end()

    def _steps(self, ctx):
        exe, image = os.path.join(ctx.root, EXE), os.path.join(ctx.root, IMAGE)
        game = os.path.join(ctx.root, "game")

        already = not self.again and ctx.done(INSTALLED_MARK, version_key())
        if not already:
            if self.steps is None:
                self.steps = load_steps()
            s = self.steps
            unpacked = not self.again and ctx.done(GAME_MARK, MARK_KEY)
            if unpacked:
                self._estimate.weights["game"] = 0
            self._step(ctx, "check", lambda: self._check(ctx, s.checks, unpacked))
            if self.again and os.path.exists(ctx._state_file):
                os.remove(ctx._state_file)      # only now: a wrong file must not cost the working game

            def unpack():
                # Once unpacked, a file that has since moved away must not stop the setup.
                if unpacked and not all(getattr(ctx, k) for k, _, _ in FILES):
                    return
                s.game_files.run(ctx)
                made = _files_in(game, os.path.join(ctx.work, "elf"), os.path.join(ctx.work, "fw"))
                if made:
                    ctx.mark(GAME_MARK, MARK_KEY, made)

            self._step(ctx, "tools", lambda: s.fetch_tools.run(ctx, self.accept_licence))
            self._step(ctx, "game", unpack)
            self._step(ctx, "translate", lambda: s.translate.run(ctx))
            self._step(ctx, "build", lambda: s.build.run(ctx))
            missing = [os.path.basename(p) for p in (exe, image) if not os.path.isfile(p)]
            if missing:
                raise SetupError("The build finished but the game is not there. Start setup again.",
                                 detail="missing: " + ", ".join(missing))
            ctx.mark(INSTALLED_MARK, version_key(), [exe, image] + _files_in(game))
        else:                                   # nothing to build: don't promise half an hour
            self._estimate.weights = dict.fromkeys(self._estimate.weights, 0)
            self._estimate.weights["tidy"] = MINUTES_TIDY

        def finish():
            if not self.keep_work and tidy(ctx):
                ctx.say("Some temporary files could not be deleted. "
                        "You can delete them later from the setup-work folder.")

        self._step(ctx, "tidy", finish)
        self.emit({"type": "done", "root": ctx.root, "exe": exe, "already": already})

    def _check(self, ctx, checks, unpacked):
        saved = remembered(ctx.root)
        for key, _, _ in FILES:
            path = self.given[key] or saved.get(key)
            if path:
                path = os.path.abspath(path)
            if unpacked and path and not os.path.isfile(path):
                path = None
            setattr(ctx, key, path)
        ctx.say(str(checks.check_pc(ctx) or "Your PC is fine."))
        if unpacked:
            return
        for i, (key, name, _) in enumerate(FILES):
            path = getattr(ctx, key)
            if not path:
                raise SetupError(f"Pick your {name} first.", BAD_FILES)
            if not os.path.isfile(path):
                raise SetupError(f"Your {name} is not where it was. Pick it again.", BAD_FILES, detail=path)
            try:
                text = getattr(checks, "check_" + key)(path)
            except SetupError as e:
                if e.code == BAD_FILES:
                    self._wrong = key           # so a launcher can mark that one file
                raise
            ctx.say(f"Your {name}: {text}")
            ctx.progress((i + 1) / len(FILES))
        tmp = os.path.join(ctx.work, "inputs.json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({k: getattr(ctx, k) for k, _, _ in FILES}, f, indent=1)
        os.replace(tmp, os.path.join(ctx.work, "inputs.json"))


# command line -------------------------------------------------------------------
class _Parser(argparse.ArgumentParser):
    def error(self, message):                   # argparse's own exit code 2 means "bad files" here
        raise SetupError(f"Setup was started with a wrong option: {message}")


def _printer(style, out):
    last = [None]

    def emit(event):
        if style == "json":
            line = json.dumps(event)
        elif event["type"] == "progress" and style == "lines":
            line = f"progress {event['overall']:.3f} {event['label']} ({event['left']})"
        elif event["type"] == "progress":
            line = f"{event['overall']:4.0%}  {event['label']}  ({event['left']})"
            if line == last[0]:
                return
            last[0] = line
        elif event["type"] == "error" and style == "lines" and event.get("input"):
            line = f"wrong-input {event['input']} " + " ".join(event["message"].split())
        elif event["type"] == "done" and style == "lines" and event.get("already"):
            line = "progress 1 Already built"
        elif event["type"] == "error":
            line = event["message"] + (f"\nLog: {event['log']}" if event["log"] else "")
        elif event["type"] == "done":
            line = f"The game is ready: {event['exe']}"
        else:
            line = event["text"]
        try:
            print(line, file=out, flush=True)
        except OSError:
            pass                                # the launcher stopped listening; carry on
    return emit


def main(argv=None, steps=None, out=None):
    argv = sys.argv[1:] if argv is None else argv
    out = out or sys.stdout
    if hasattr(out, "reconfigure"):
        out.reconfigure(encoding="utf-8", errors="replace")
    p = _Parser(prog="engine.py", description="Set up the game from your own three files.")
    p.add_argument("--prepare", action="store_true", help="do the whole setup (the default)")
    for _, name, option in FILES:
        p.add_argument("--" + option, help="your " + name)
    p.add_argument("--root", help="where to install (default: the folder above setup)")
    p.add_argument("--jobs", type=int, help="how many programs to run at once")
    p.add_argument("--accept-build-tools-licence", action="store_true",
                   help="accept https://go.microsoft.com/fwlink/?LinkId=2179911")
    p.add_argument("--json", action="store_true", help="one JSON object per line")
    p.add_argument("--progress-lines", action="store_true", help="progress as RecompLauncher reads it")
    p.add_argument("--keep-work", action="store_true", help="keep the temporary files")
    try:
        a = p.parse_args(argv)
    except SetupError as e:
        _printer("json" if "--json" in argv else "", out)({"type": "error", "code": FAILED, "message": e.message, "log": None})
        return FAILED

    setup = Setup(root=a.root or None, pkg=a.game or None, rap=a.rap or None, pup=a.firmware or None,
                  jobs=max(1, a.jobs) if a.jobs else None, emit=_printer("json" if a.json else "lines" if a.progress_lines else "", out), steps=steps,
                  accept_licence=a.accept_build_tools_licence, keep_work=a.keep_work)
    previous = None
    if threading.current_thread() is threading.main_thread():
        previous = signal.signal(signal.SIGINT, lambda *_: setup.cancel())
    redirected, sys.stdout = sys.stdout, sys.stderr    # a stray print must not break the JSON lines
    try:
        return setup.run()
    finally:
        sys.stdout = redirected
        if previous is not None:
            signal.signal(signal.SIGINT, previous)


if __name__ == "__main__":
    sys.exit(main())
