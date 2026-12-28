"""Run the title's own SPU jobs on memory saved from a run, compiled and interpreted, and compare.

    python job_compare.py [--from ADDR] [--to ADDR] [--only BINARY,...] [--each] [--max N]

Needs work/spurs_test/spurs_test.exe (build_spurs_test.bat) and the saved memory work/tmp/snap5.bin with
its index snap5.json. Job descriptors are found in the title's job buffers between --from and --to.
--each runs every job in a process of its own. --sync N puts a SYNC after every N jobs (0: none).
--spus N lets N SPUs share the jobs; with more than one the order varies and so do the
addresses the jobs take from their shared output buffers. One at a time: two runs share their files in work/tmp and
then report false differences. --patch ADDR=WORD changes a word of the memory first, --repeat N queues the jobs N times.
"""
import argparse, collections, json, os, re, struct, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
T, S = f"{ROOT}/work/tmp", f"{ROOT}/work/spurs_test"
a = argparse.ArgumentParser()
a.add_argument("--from", dest="lo", type=lambda x: int(x, 16), default=0x405B2F00)
a.add_argument("--to", dest="hi", type=lambda x: int(x, 16), default=0x405B6600)
a.add_argument("--only", default=""); a.add_argument("--each", action="store_true"); a.add_argument("--max", type=int, default=500)
a.add_argument("--patch", action="append", default=[]); a.add_argument("--repeat", type=int, default=1)
a.add_argument("--spus", type=int, default=1)
a.add_argument("--list", default="", help="descriptor addresses, in this order")
a.add_argument("--sync", type=int, default=1); a.add_argument("--exe", default="spurs_test.exe"); a.add_argument("--timeout", type=int, default=20)
a.add_argument("--snap", default="snap5", help="saved memory: work/tmp/<this>.bin and .json")
a = a.parse_args()
idx = json.load(open(f"{T}/{a.snap}.json"))
snap = open(f"{T}/{a.snap}.bin", "rb").read()
PATCH = [tuple(int(x, 16) for x in p.split("=")) for p in a.patch]
for ea, w in PATCH:
    off = next(o + ea - b for b, r, o in idx if b <= ea < b + r)
    snap = snap[:off] + struct.pack(">I", w) + snap[off + 4:]
SNAP = f"{T}/{a.snap}.bin"
if PATCH:
    SNAP = f"{T}/{a.snap}_patched.bin"
    open(SNAP, "wb").write(snap)
at = lambda ea, n: next(snap[o + ea - b:o + ea - b + n] for b, r, o in idx if b <= ea < b + r)
known = {int(m[1], 16): m[0] for m in re.findall(r"(job_([0-9A-F]+))", " ".join(os.listdir(f"{ROOT}/work/spu_lifted"))) for m in [(m[0], m[1])]}
only = {int(x, 16) for x in a.only.split(",") if x}
jobs = []
for ea in range(a.lo, a.hi, 0x80):
    hi, b = struct.unpack(">II", at(ea, 8))
    if hi == 0 and b in known and (not only or b in only): jobs.append((ea, b))
if a.list: jobs = [(int(x, 16), struct.unpack(">I", at(int(x, 16) + 4, 4))[0]) for x in a.list.split(",")]
jobs = jobs[:a.max] * a.repeat
print(len(jobs), "jobs:", dict(collections.Counter(known[b] for _, b in jobs)))


def run(ids, interp, tag):
    out, lst = f"{T}/jobs_{tag}.bin", f"{T}/jobs_{tag}.txt"
    with open(lst, "w") as f:
        for b, r, o in idx: f.write(f"mem {b:x} {r:x} {o:x} {SNAP}\n")
        for ea, _ in ids: f.write(f"job {ea:x}\n")
        f.write(f"out {out}\n")
    if os.path.exists(out): os.remove(out)
    env = dict(os.environ, SPURS_JOBS=lst, SPURS_JOBS_SYNC=str(a.sync), SPURS_JOBS_SPUS=str(a.spus), SPU_INTERP_UNLIFTED="1", SLY4_LIBSRE_IMAGE=f"{ROOT}/work/libsre/libsre_image.bin")
    if interp: env["SPURS_JOBS_INTERP"] = "1"
    p = subprocess.run([f"{S}/{a.exe}", f"{ROOT}/work/elf/EBOOT.elf", str(a.timeout)], cwd=S, env=env, capture_output=True, text=True, errors="replace")
    log = p.stdout + p.stderr
    open(f"{T}/jobs_{tag}.log", "w", errors="replace").write(log)
    t = re.search(r"jobs done in (\d+) ms", log)
    return p.returncode, int(t[1]) if t else None, open(out, "rb").read() if os.path.exists(out) else b"", log


SKIP = [(0x405AD000, 0x405B2F00), (0x0116B600, 0x0116BA80), (0x00020000, 0x00021000), (0x30000000, 0x30040000), (0x0D000000, 0x10000000), (0xD0000000, 0xE0000000)]
def differ(x, y, base):
    d, o = [], 0
    for b, r, _ in idx:
        for p in range(0, r, 16):
            if x[o + p:o + p + 16] != y[o + p:o + p + 16] and not any(l <= b + p < h for l, h in SKIP): d.append(b + p)
        o += r
    return d
def changed(x):
    n, o = 0, 0
    for b, r, off in idx:
        if x[o:o + r] != snap[off:off + r]:
            n += sum(x[o + p:o + p + 16] != snap[off + p:off + p + 16] and not any(l <= b + p < h for l, h in SKIP) for p in range(0, r, 16))
        o += r
    return n


bad = 0
for ids in ([[j] for j in jobs] if a.each else [jobs]):
    rc, tc, mc, lc = run(ids, False, "compiled"); ri, ti, mi, li = run(ids, True, "interpreted")
    d = differ(mc, mi, 0) if mc and mi else None
    ok = rc == 0 and ri == 0 and d == []
    bad += not ok
    if not a.each or not ok:
        print(" ".join(f"{e:X}/{known[b]}" for e, b in ids[:3]), f"compiled exit {rc} {tc} ms, interpreted exit {ri} {ti} ms;",
              "16-byte pieces written", changed(mc) if mc else "-", "different", None if d is None else len(d), [hex(x) for x in (d or [])[:8]],
              "unlifted entries (compiled)", len(re.findall("branched into unlifted", lc)))
print("processes with a difference or failure:", bad)
sys.exit(bad != 0)
