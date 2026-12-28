"""Copy a tested build from work/build to the port's folder, where the play files and RecompLauncher start it.

    python install_play_build.py [log ...]     logs of runs (port/tools/run.py) that this very build has passed
    python install_play_build.py --check       says only which build is installed and whether it is whole
    python install_play_build.py --from=<dir> <log> ...    a build from another folder, such as one with a single fix

work/build is for building only. Every log must name this build (its "[start] program" line has the link time), must have run for
at least 60 s and must be free of faults. With no log a short start of its own is done first, as far as the title.
Nothing is copied while a game runs. The build that was there stays in work/tmp/exe/play_<link time>_<sha1>, with its map.
"""
import datetime
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILD, KEPT = os.path.join(ROOT, "work", "build"), os.path.join(ROOT, "work", "tmp", "exe")
EXE, MAP = "Sly4Recomp.exe", "Sly4Recomp.map"
FILES = [EXE, "libsre_image.bin"]        # all that the program reads from its own folder; every DLL it uses comes with Windows 10 (port/CMakeLists.txt keeps Microsoft's C++ runtime inside)
FAULT = r"HALT-ASSERT|no flip for|gave up|\[CRASH"


def sha(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha1").hexdigest()


def linked(exe):
    """The link time in the program's header."""
    with open(exe, "rb") as f:
        head = f.read(4096)
    at = struct.unpack_from("<I", head, 0x3C)[0]
    if head[at:at + 4] != b"PE\0\0":
        raise SystemExit(f"{exe} is not a program")
    return struct.unpack_from("<I", head, at + 8)[0]


def map_time(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        m = re.search(r"Timestamp is ([0-9a-f]+)", f.read(500))
    return int(m[1], 16) if m else None


def keep(exe, map_file):
    """A copy of the program and its map under its own name; the names in a crash report need the map of the same build."""
    at = linked(exe)
    into = os.path.join(KEPT, f"play_{datetime.datetime.fromtimestamp(at):%Y%m%d_%H%M%S}_{sha(exe)[:8]}")
    os.makedirs(into, exist_ok=True)
    for path in [exe] + ([map_file] if os.path.exists(map_file) and map_time(map_file) == at else []):
        copy = os.path.join(into, os.path.basename(path))
        if not os.path.exists(copy):
            shutil.copy2(path, copy)
        if sha(copy) != sha(path):
            raise SystemExit(f"{copy} is not a true copy: nothing installed")
    return into


def check_log(path, at):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    m = re.search(r"\[start\] program (.*), linked .* \(([0-9a-f]{8})\)", text)
    if not m or int(m[2], 16) != at:
        raise SystemExit(f"{path} is from {'another build: ' + m[0] if m else 'a build that does not say its name'}")
    beats = [float(x) for x in re.findall(r"\[beat\] ([\d.]+) s", text)]
    if faults := re.findall(FAULT, text):
        raise SystemExit(f"{path} has faults: {', '.join(sorted(set(faults)))}")
    if not beats or beats[-1] < 60:
        raise SystemExit(f"{path} ran for {beats[-1] if beats else 0:.0f} s; 60 are wanted")
    print(f"passed: {os.path.relpath(path, ROOT)}, {beats[-1]:.0f} s, no fault")


def short_start():
    subprocess.run([sys.executable, os.path.join(ROOT, "port", "tools", "run.py"), "--seconds", "65", "--env", "PAD_NO_HOST=pads"], check=True,
                   stdout=subprocess.DEVNULL)
    logs = os.path.join(ROOT, "work", "logs", "run")
    return max((os.path.join(logs, x) for x in os.listdir(logs) if x.endswith(".log")), key=os.path.getmtime)


def running():
    return EXE in subprocess.run(["tasklist", "/fi", f"imagename eq {EXE}", "/nh"], capture_output=True, text=True).stdout


def main():
    logs, build = [x for x in sys.argv[1:] if not x.startswith("--")], next((x[7:] for x in sys.argv[1:] if x.startswith("--from=")), BUILD)
    if build != BUILD and not logs and "--check" not in sys.argv:
        raise SystemExit("a build from another folder needs the log of a run that it has passed")
    top, new = os.path.join(ROOT, EXE), os.path.join(build, EXE)
    if "--check" in sys.argv:
        for name in FILES:
            print(f"{name}: {sha(os.path.join(ROOT, name))}")
        print(f"linked {datetime.datetime.fromtimestamp(linked(top))} ({linked(top):08x})")
        return
    if running():
        raise SystemExit("a game is running: nothing done")
    at = linked(new)
    if map_time(os.path.join(build, MAP)) != at:
        raise SystemExit(f"{build} has the map of another build: build again")
    for log in logs or [short_start()]:
        check_log(log, at)

    if os.path.exists(top):
        print("kept:", os.path.relpath(keep(top, os.path.join(KEPT, "no.map")), ROOT))
    keep(new, os.path.join(build, MAP))
    if running():
        raise SystemExit("a game was started meanwhile: nothing installed")
    for name in reversed(FILES):         # the program last
        source, target = os.path.join(build, name), os.path.join(ROOT, name)
        shutil.copy2(source, target + ".new")
        if sha(target + ".new") != sha(source):
            os.remove(target + ".new")
            raise SystemExit(f"{name}: the copy differs, nothing replaced")
        os.replace(target + ".new", target)
        print(f"{name}: {sha(target)}, {'the same as' if sha(target) == sha(source) else 'DIFFERS FROM'} the build's")
    print(f"installed: linked {datetime.datetime.fromtimestamp(at)} ({at:08x})")


if __name__ == "__main__":
    main()
