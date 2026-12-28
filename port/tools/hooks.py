"""The functions the port replaces, from port/hooks.txt.

hooks.py                        check: the list, the port's code and work/lifted name the same functions
hooks.py --translate <folder>   translate the game's code into that (new) folder with these hooks; the game must be
                                unpacked and work/loader and work/functions.json made. JOBS=8 sets the processes."""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CODE_END = "0xABF680"


def read(path=os.path.join(ROOT, "port", "hooks.txt")):
    """The addresses, in the file's order. Every address needs its comment."""
    out = []
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.strip()
            if not line or line[0] == "#":
                continue
            m = re.fullmatch(r"0x([0-9A-Fa-f]{1,8})\s+#\s*\S.*", line)
            if not m or int(m[1], 16) in out:
                raise ValueError(f"{path}:{n}: expected a new address and what it is for: {line}")
            out.append(int(m[1], 16))
    return out


def args(hooks):
    return [a for h in hooks for a in ("--hook", f"0x{h:X}")]


def used_by_port():
    found = set()
    for path in glob.glob(os.path.join(ROOT, "port", "*.cpp")):
        with open(path, encoding="utf-8", errors="replace") as f:
            found |= {int(a, 16) for a in re.findall(r"^void func_([0-9A-F]{8})_lifted\(", f.read(), re.M)}
    return found


def in_lifted(folder):
    found = set()
    for path in glob.glob(os.path.join(folder, "ppu_recomp_*.cpp")):
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                m = line.startswith("void func_") and re.match(r"void func_([0-9A-F]{8})_lifted\(ppu_context\* ctx\) \{", line)
                if m:
                    found.add(int(m[1], 16))
    return found


def check(folder):
    hooks, ok = set(read()), True
    for what, there in (("the port's code", used_by_port()), (folder, in_lifted(folder))):
        for h in sorted(hooks ^ there):
            ok = False
            print(f"0x{h:08X}: {'in hooks.txt but not in ' if h in hooks else 'not in hooks.txt but in '}{what}")
    print(f"{len(hooks)} hooks, " + ("all in step" if ok else "NOT in step"))
    return 0 if ok else 1


def main(argv):
    work = os.path.join(ROOT, "work")
    if argv[:1] == ["--translate"] and len(argv) == 2:
        out = os.path.abspath(argv[1])
        if os.path.exists(out):
            sys.exit(f"{out} is already there; give a new folder")
        tool = os.path.join(ROOT, "ps3recomp", "tools", "ppu_lifter.py")
        code = subprocess.call([sys.executable, tool, os.path.join(work, "elf", "EBOOT.elf"),
                                "--functions", os.path.join(work, "functions.json"),
                                "--hle-stubs", os.path.join(work, "loader", "EBOOT.imports.json"), "--code-end", CODE_END, *args(read()),
                                "--jobs", os.environ.get("JOBS", "8"), "--output", out], cwd=work)
        return code or check(out)
    if argv:
        sys.exit(__doc__)
    return check(os.path.join(work, "lifted"))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
