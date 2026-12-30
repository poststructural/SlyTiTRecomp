"""The game's files, made from the player's package, licence and firmware file.

    root/game/PS3_GAME/...        the unpacked game, with EBOOT.elf and the decrypted archive
    work/elf/EBOOT.elf            the program, for the translation
    work/fw/libsre.prx            the one firmware module the translation needs

A temporary copy of RPCS3 does all the unpacking and decrypting, so nothing we ship
holds a key, and is removed again. The finished folder is moved into place in one go.
After a stop only the two small results are kept: unpacking again takes under a minute.

    python game_files.py --root <dir> --pkg <file> --rap <file> --pup <file>
"""
import argparse
import contextlib
import os
import shutil
import sys
import threading
import time

import checks
import sevenzip
from common import BAD_FILES, BAD_PC, CANCELLED, FAILED, Cancelled, Ctx, SetupError, sha256

KEY = 1                          # raise when what this step makes changes
TITLE = "NPUA80875"
ARCHIVE = os.path.join("USRDIR", "Sly4.psarc.edat")
ARCHIVE_SIZE = 9_806_986_437     # decrypted
# What the one accepted package unpacks to. RPCS3's exit code says nothing, so these do.
UNPACKED_FILES = 55
UNPACKED_BYTES = 16_839_320_595
NEEDED_GB = 27.5                 # the unpacked game, the decrypted archive beside it, RPCS3
# The translation has addresses of these two exact files built in.
ELF_SHA256 = "9127949d5880ab188e285a2b7f771efa705231d8f7dda73c94eb0905cee69c27"
PRX_SHA256 = "9e7ee6edc99b1d372686cf927b883b18f19ed4d32d1faf35e214cca4ae0737b6"
RUNTIME = ("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll")

WRONG_LICENCE = "This licence file does not belong to this game. Pick the .rap that came with your purchase."


def _paths(ctx):
    final = os.path.join(ctx.root, "game", "PS3_GAME")
    return {"final": final, "old": final + ".old",
            "elf": os.path.join(ctx.work, "elf", "EBOOT.elf"),
            "prx": os.path.join(ctx.work, "fw", "libsre.prx")}


def _files(folder):
    return [os.path.join(d, n) for d, _, names in os.walk(folder) for n in names]


def _size(folder):
    total = 0
    for path in _files(folder):
        with contextlib.suppress(OSError):              # renamed while we looked
            total += os.path.getsize(path)
    return total


def _decrypted(path):
    if not os.path.isfile(path) or os.path.getsize(path) != ARCHIVE_SIZE:
        return False
    with open(path, "rb") as f:
        return f.read(4) == b"PSAR"


def _retry(action, *args):
    """Virus scanners hold new files for a moment."""
    for attempt in range(20):
        try:
            return action(*args)
        except PermissionError:
            if attempt == 19:
                raise
            time.sleep(0.5)


def _remove(folder):
    if os.path.isdir(folder):
        for _ in range(20):
            shutil.rmtree(folder, ignore_errors=True)
            if not os.path.exists(folder):
                return
            time.sleep(0.5)


def _place(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    _retry(os.replace, source, target)


def _span(ctx, start, end, text):
    return lambda fraction: ctx.progress(start + (end - start) * min(1.0, fraction), text)


# the temporary RPCS3 ----------------------------------------------------------
class _Rpcs3:
    def __init__(self, ctx):
        self.ctx = ctx
        self.folder = os.path.join(ctx.work, "rpcs3-temp")
        self.app = os.path.join(self.folder, "app")
        self.exdata = os.path.join(self.app, "dev_hdd0", "home", "00000001", "exdata")
        self.ready = False

    def __enter__(self):
        self.close()                                    # left by a run that was killed
        return self

    def __exit__(self, *error):
        self.close()

    def close(self):
        with contextlib.suppress(OSError):
            os.remove(os.path.join(self.exdata, checks.CONTENT_ID + ".rap"))
        _remove(self.folder)

    def start(self):
        if self.ready:
            return
        import fetch_tools
        self.ctx.say("Getting RPCS3, which reads the PS3 files")
        archive = fetch_tools.rpcs3(self.ctx)
        os.makedirs(self.app, exist_ok=True)
        try:
            sevenzip.unpack(archive, self.app, self.ctx.check)     # not Windows' tar.exe: some have no LZMA
        except sevenzip.BadArchive as e:
            raise SetupError("RPCS3 could not be unpacked. Start setup again.", detail=str(e))
        self._runtime()
        self.ready = True

    def _runtime(self):
        """RPCS3 needs Microsoft's C++ runtime, which a new PC may not have."""
        system = os.path.join(os.environ["SystemRoot"], "System32")
        for name in RUNTIME:
            if os.path.exists(os.path.join(system, name)):
                continue
            ours = os.path.join(self.ctx.tools, "redist", name)     # fetched with the build tools
            if not os.path.isfile(ours):
                raise SetupError("Windows is missing Microsoft's C++ runtime. Install it from "
                                 "https://aka.ms/vs/17/release/vc_redist.x64.exe and press Install again.", BAD_PC)
            shutil.copy(ours, os.path.join(self.app, name))
        if not os.path.exists(os.path.join(system, "vulkan-1.dll")):
            raise SetupError("Your graphics driver is missing a part (vulkan-1.dll). "
                             "Update the graphics driver and press Install again.", BAD_PC)

    def run(self, args, timeout):
        self.start()
        return self.ctx.run([os.path.join(self.app, "rpcs3.exe"), "--headless", *args], "rpcs3.log",
                            cwd=self.app, ok=None, timeout=timeout)

    def licence(self):
        self.start()
        os.makedirs(self.exdata, exist_ok=True)
        shutil.copyfile(self.ctx.rap, os.path.join(self.exdata, checks.CONTENT_ID + ".rap"))


def _copy(source, target):
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copyfile(source, target + ".tmp")
    _place(target + ".tmp", target)


def _program(ctx, rpcs3, tree):
    """Decrypt the unpacked EBOOT.BIN: this also proves the licence, early."""
    p = _paths(ctx)
    made = os.path.join(tree, "USRDIR", "EBOOT.elf")
    if ctx.done("game_files.program", KEY):
        _copy(p["elf"], made)
        return
    ctx.say("Checking your licence")
    rpcs3.licence()
    code = rpcs3.run(["--decrypt", os.path.join(tree, "USRDIR", "EBOOT.BIN")], 60)
    if not os.path.isfile(made):
        if code == 0:
            raise SetupError(WRONG_LICENCE, BAD_FILES)
        raise SetupError(f"RPCS3 could not run (code {code}). The log is {os.path.join(ctx.logs, 'rpcs3.log')}")
    if sha256(made) != ELF_SHA256:
        raise SetupError("This copy of the game is different from the one that was tested "
                         "(US version 1.00), so it cannot be used.", BAD_FILES)
    _copy(made, p["elf"])
    ctx.mark("game_files.program", KEY, [p["elf"]])


def _firmware(ctx, rpcs3):
    p = _paths(ctx)
    ctx.say("Reading the PS3 firmware")
    rpcs3.start()
    code = rpcs3.run(["--installfw", os.path.abspath(ctx.pup)], 600)
    # RPCS3 ends with an error code here even when it worked, so look at what it made.
    module = os.path.join(rpcs3.app, "dev_flash", "sys", "external", "libsre.sprx")
    made = os.path.join(rpcs3.folder, "libsre.prx")
    if os.path.isfile(module):
        source = shutil.copy(module, rpcs3.folder)
        rpcs3.run(["--decrypt", source], 60)
    if not os.path.isfile(made):
        raise SetupError("The firmware file could not be read. Download PS3UPDAT.PUP from Sony again.",
                         BAD_FILES, f"installfw code {code}")
    if sha256(made) != PRX_SHA256:
        raise SetupError("This firmware's files are different from the tested ones. "
                         "Use PS3 firmware version 4.93.", BAD_FILES)
    _place(made, p["prx"])
    ctx.mark("game_files.firmware", KEY, [p["prx"]])


# the package ------------------------------------------------------------------
def _unpack(ctx, rpcs3, progress):
    """Let RPCS3 install the package into its own folder; returns that game folder."""
    rpcs3.start()
    games = os.path.join(rpcs3.app, "dev_hdd0", "game")
    tree = os.path.join(games, TITLE)
    ctx.say("Unpacking the game (16 GB)")
    with _watch(lambda: _size(games), UNPACKED_BYTES, progress):
        code = rpcs3.run(["--installpkg", os.path.abspath(ctx.pkg)], 3600)
    files, size = len(_files(tree)), _size(tree)
    if files != UNPACKED_FILES or size != UNPACKED_BYTES:
        raise SetupError("The game did not unpack completely. Press Install to try again. If it happens "
                         "again, download the package again.", BAD_FILES,
                         f"installpkg code {code}: {files} files, {size} bytes")
    return tree


# the archive ------------------------------------------------------------------
def _check_archive(ctx, path):
    lines = []
    code = ctx.run([ctx.py, os.path.join(ctx.src, "port", "tools", "check_psarc.py"), path],
                   "check_psarc.log", line=lines.append, ok=None, env=dict(os.environ, PYTHONUTF8="1"))
    return code == 0 and any(x.startswith("offsets ok True") for x in lines) \
        and any(x.startswith("sampled") and x.endswith("bad 0") for x in lines)


@contextlib.contextmanager
def _watch(measure, expected, progress):
    """RPCS3 prints nothing while it works, so follow the size of what it writes."""
    stop = threading.Event()

    def watch():
        while not stop.wait(0.5):
            try:
                progress(measure() / expected)
            except Cancelled:
                return

    thread = threading.Thread(target=watch, daemon=True)
    thread.start()
    try:
        yield
    finally:
        stop.set()
        thread.join()


def _archive(ctx, rpcs3, tree, progress, check_progress):
    archive = os.path.join(tree, ARCHIVE)
    made = archive + ".unedat"
    ctx.say("Decrypting the game's archive (10 GB)")
    rpcs3.licence()
    with _watch(lambda: os.path.getsize(made) if os.path.exists(made) else 0, ARCHIVE_SIZE, progress):
        code = rpcs3.run(["--decrypt", archive], 3600)
    if not os.path.isfile(made):
        if code == 0:
            raise SetupError(WRONG_LICENCE, BAD_FILES)
        raise SetupError(f"RPCS3 could not run (code {code}). The log is {os.path.join(ctx.logs, 'rpcs3.log')}")
    ctx.say("Checking the game's archive")
    check_progress(0)
    if os.path.getsize(made) != ARCHIVE_SIZE or not _check_archive(ctx, made):
        raise SetupError("The game's archive did not decrypt correctly. The package is probably damaged: "
                         "download it again, then press Install.", BAD_FILES)
    _place(made, archive)                           # also deletes the encrypted one


# the step ---------------------------------------------------------------------
def _move_into_place(ctx, tree):
    """An older game stays until the new one is complete and in its place."""
    p = _paths(ctx)
    if os.path.exists(p["final"]):
        _retry(os.replace, p["final"], p["old"])
    try:
        _place(tree, p["final"])
    except OSError:
        if os.path.exists(p["old"]):
            os.replace(p["old"], p["final"])
        raise
    _remove(p["old"])


def _finish(ctx):
    p = _paths(ctx)
    ctx.mark("game_files", KEY, _files(p["final"]) + [p["elf"], p["prx"]])


def run(ctx):
    p = _paths(ctx)
    if os.path.isdir(p["old"]):                         # stopped while swapping folders
        if os.path.exists(p["final"]):
            _remove(p["old"])
        else:
            os.replace(p["old"], p["final"])
    if ctx.done("game_files", KEY):
        ctx.say("The game files are ready")
        ctx.progress(1)
        return
    have_firmware = ctx.done("game_files.firmware", KEY)
    # Stopped between moving the finished folder into place and writing that down. If it was
    # written down before, a file has since gone or changed, and everything is made again.
    if "game_files" not in ctx._state() and have_firmware and ctx.done("game_files.program", KEY) \
            and _decrypted(os.path.join(p["final"], ARCHIVE)) \
            and os.path.isfile(os.path.join(p["final"], "USRDIR", "EBOOT.elf")):
        _finish(ctx)
        ctx.progress(1)
        return

    # all the player's files are looked at before any long work
    checks.check_pkg(ctx.pkg)
    checks.check_rap(ctx.rap)
    if not have_firmware:
        checks.check_pup(ctx.pup)

    with _Rpcs3(ctx) as rpcs3:
        ctx.need_space(NEEDED_GB, "Unpacking the game")
        ctx.progress(0.001, "Preparing")
        tree = _unpack(ctx, rpcs3, _span(ctx, 0.03, 0.38, "Unpacking the game"))
        _program(ctx, rpcs3, tree)
        ctx.progress(0.40, "Preparing")
        if not have_firmware:
            _firmware(ctx, rpcs3)
        _archive(ctx, rpcs3, tree, _span(ctx, 0.50, 0.97, "Decrypting the game's archive"),
                 _span(ctx, 0.97, 1.0, "Checking the game's archive"))
        _move_into_place(ctx, tree)
        _finish(ctx)
    ctx.progress(1)


def main():
    a = argparse.ArgumentParser(description="Make the game files.")
    a.add_argument("--root", required=True)
    a.add_argument("--pkg")
    a.add_argument("--rap")
    a.add_argument("--pup")
    a.add_argument("--jobs", type=int)
    a = a.parse_args()
    shown = [None]

    def emit(event):
        if event["type"] == "message":
            print(event["text"], flush=True)
        else:
            percent = int(event["fraction"] * 100)
            if percent != shown[0]:
                shown[0] = percent
                print(f"  {percent}% {event['text']}", flush=True)

    try:
        ctx = Ctx(a.root, pkg=a.pkg, rap=a.rap, pup=a.pup, jobs=a.jobs, emit=emit)
        ctx.step = "game files"
        run(ctx)
    except SetupError as e:
        print(e.message, e.detail, file=sys.stderr)
        return e.code
    except (Cancelled, KeyboardInterrupt):
        print("Stopped.", file=sys.stderr)
        return CANCELLED
    except OSError as e:
        print(f"Setup could not write or read a file: {e}", file=sys.stderr)
        return FAILED
    return 0


if __name__ == "__main__":
    sys.exit(main())
