"""Name the addresses in a run log: every "rva=0x..." gets the function from the linker map.

    python symbolize.py <log> [map]        (map: that of the build named in the log, from work/build or work/tmp/exe)
"""
import bisect
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def load(path):
    syms, base = [], 0x140000000
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if m := re.match(r"\s*Preferred load address is ([0-9a-fA-F]+)", line):
                base = int(m[1], 16)
            elif m := re.match(r"\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{16})\s", line):
                syms.append((int(m[2], 16) - base, m[1]))
    syms.sort()
    return [a for a, _ in syms], [n for _, n in syms]


def map_of(log):
    """Logs from before 2026-12-27 11:00 don't name their build: then the newest map, as before."""
    newest = os.path.join(ROOT, "work", "build", "Sly4Recomp.map")
    with open(log, encoding="utf-8", errors="replace") as f:
        m = re.search(r"\[start\] program .*, linked .* \(([0-9a-f]{8})\)", f.read(20000))
    if not m:
        print("the log doesn't name its build: work/build's map is used, which may be another's", file=sys.stderr)
        return newest
    for path in [newest] + glob.glob(os.path.join(ROOT, "work", "tmp", "exe", "*", "*.map")):
        with open(path, encoding="utf-8", errors="replace") as f:
            if f"Timestamp is {m[1]}" in f.read(500):
                return path
    raise SystemExit(f"no map of the build {m[1]}")


def main():
    addrs, names = load(sys.argv[2] if len(sys.argv) > 2 else map_of(sys.argv[1]))

    def name(m):
        a = int(m[1], 16)
        i = bisect.bisect_right(addrs, a) - 1
        return m[0] if i < 0 else f"{m[0]} {names[i]}+0x{a - addrs[i]:X}"

    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        for line in f:
            sys.stdout.write(re.sub(r"rva=0x([0-9a-fA-F]+)", name, line))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
