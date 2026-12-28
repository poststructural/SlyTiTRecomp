#!/usr/bin/env python3
"""Lift every SPU program of the title and of the console's own libsre into
<out>/<name>/spu_recomp.c, and write <out>/sly4_spu_register.c.

usage: lift_spu.py --ps3recomp DIR --work DIR --out DIR [--jobs N] [--only NAME,...]

Inputs (all the owner's own files, never committed): work/elf/EBOOT.elf,
work/spu_images/*.elf, work/spu_libsre/*.elf, work/libsre/libsre_image.bin.

Five kinds of program, by how the runtime recognises them:
  elf     SPU ELF, by content fingerprint (and as a SPURS task, by ELF address)
  kernel  the two SPURS kernels inside libsre, by content fingerprint
  policy  raw policy module at LS 0xA00, by the address it is DMAed from
  job     "JOBCRT Ver14" SPURS job: position independent, lifted at CANON
  audio   C0DEC0DE module linked at LS 0x4000 (brb/scream audio)
"""
import argparse, json, os, re, struct, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

ap = argparse.ArgumentParser()
for a in ("--ps3recomp", "--work", "--out"): ap.add_argument(a, required=True)
ap.add_argument("--jobs", type=int, default=10); ap.add_argument("--only", default="")
A = ap.parse_args()
TOOLS = os.path.join(os.path.abspath(A.ps3recomp), "tools"); sys.path.insert(0, TOOLS)
from wrap_spu_elf import wrap
from find_spu_functions import detect_functions
from build_spu_workloads import apply_native_hooks, debase_includes, fnv1a64, img_size, text_fp
import lift_jobmods as LJ
from spu_disasm import disassemble_spu
from spu_jump_tables import switch_targets

W, OUT = os.path.abspath(A.work), os.path.abspath(A.out)
CANON, ELF_DELTA, LIBSRE = 0x4000, 0x10000, 0x30000000
rd = lambda p: open(p, "rb").read()
eboot, sre = rd(f"{W}/elf/EBOOT.elf"), rd(f"{W}/libsre/libsre_image.bin")
be = lambda b, o: struct.unpack_from(">I", b, o)[0]
at = lambda ea, n: eboot[ea - ELF_DELTA:ea - ELF_DELTA + n]
RET = b"\x35\x00\x00\x00"                       # bi $r0


def last_return(raw, base, limit=None):
    """End of code where nothing marks it: one past the last `bi $r0`."""
    e = max((o for o in range(0, limit or len(raw), 4) if raw[o:o + 4] == RET), default=None)
    return base + e + 4 if e is not None else base + len(raw)


def hidden_entries(raw, base):
    """Entries nothing branches to directly. (a) `brsl $N,.+4; ai $N,$N,8; bi $N`, by which a routine finds its own address,
    goes on right behind itself. (b) A file's static constructors and destructors, `il $3,1` or `il $3,0; ila $4,0xFFFF; br`
    after an unconditional branch, are named by a list of pointers only."""
    w = [be(raw, o) for o in range(0, len(raw) - 3, 4)]; out = set()
    for i in range(1, len(w) - 4):
        n = w[i] & 0x7F
        if w[i] == 0x33000080 | n and w[i + 1] == 0x1C020000 | n << 7 | n and w[i + 2] & ~0xC0000 == 0x35000000 | n << 7:
            out.add(base + 4 * (i + 3))
        elif w[i] in (0x40800003, 0x40800083):
            rest = [x for x in w[i + 1:i + 5] if x not in (0x00200000, 0x40200000, 0x4020007F)][:2]
            before = next(x for x in w[i - 1::-1] if x not in (0x00200000, 0x40200000, 0x4020007F))
            if rest[0] == 0x427FFF84 and rest[1] >> 23 == 0x064 and (before >> 23 == 0x064 or before >> 21 == 0x1A8):
                out.add(base + 4 * i)
    return sorted(out)


progs, nid = [], 40        # ids 1, 2, 22, 23, 100, 200.. mean title-specific things to the runtime
def add(**k):
    global nid
    k["id"] = nid; nid += 1; progs.append(k)


def elf_prog(path, kind, name, ea):
    b = rd(path); u = lambda o, n=4: int.from_bytes(b[o:o + n], "big")
    execs = []
    for i in range(u(0x2C, 2)):
        p = u(0x1C) + 32 * i
        if u(p) == 1 and u(p + 24) & 1: execs.append((u(p + 8), b[u(p + 4):u(p + 4) + u(p + 16)]))
    rng = [(u(o + 12), u(o + 12) + u(o + 20)) for o in (u(0x20) + 40 * i for i in range(u(0x30, 2)))
           if u(o + 8) & 4 and u(o + 20)]
    lo = min(v for v, _ in execs); hi = max(v + len(s) for v, s in execs)
    if kind == "kernel": rng = [(v, v + len(s)) for v, s in execs]
    if not rng: rng = [(v, last_return(s, v)) for v, s in execs]
    flat = bytearray(hi - lo)
    for v, s in execs:
        for a, e in rng:
            if v <= a < v + len(s): flat[a - lo:min(e, v + len(s)) - lo] = s[a - v:min(e, v + len(s)) - v]
    add(name=name, kind=kind, ea=ea, raw=bytes(flat), base=lo, entry=u(0x18), ranges=rng,
        fp=fnv1a64(b[:img_size(b)]), tfp=text_fp(b), size=len(b))


for i, f in enumerate(sorted(os.listdir(f"{W}/spu_images"))):
    ea = int(re.search(r"at_([0-9A-F]+)", f)[1], 16) + ELF_DELTA
    elf_prog(f"{W}/spu_images/{f}", "elf", f"task_{ea:06X}", ea)
for i, f in enumerate(sorted(os.listdir(f"{W}/spu_libsre"))):
    ea = int(re.search(r"at_([0-9A-F]+)", f)[1], 16)
    elf_prog(f"{W}/spu_libsre/{f}", "kernel", f"spurs_kernel{i + 1}", ea)


def raw_prog(kind, name, ea, raw, base, entry, end):
    add(name=name, kind=kind, ea=ea, raw=raw, base=base, entry=entry, ranges=[(base, end)], size=len(raw))


for name, off, n in (("pm_system", 0x21480, 0x2200), ("pm_taskset", 0x23680, 0x1E40),
                     ("pm_26300", 0x26300, 0x3E30), ("pm_2A180", 0x2A180, 0x3E30)):
    raw = sre[off:off + n]
    raw_prog("policy", name, LIBSRE + off, raw, 0xA00, 0xA00, last_return(raw, 0xA00))
raw = at(0xF02280, 0x2FD0)
raw_prog("policy", "pm_audio", 0xF02280, raw, 0xA00, 0xA00, last_return(raw, 0xA00))
# "WWSJ" job manager: its data sits between two pieces of code and holds two
# tables of absolute handler addresses, at 0x1370 (9) and 0x16A0 (8).
progs[-1]["ranges"] = [(0xA00, 0x1000), (0x16C0, progs[-1]["ranges"][0][1])]
progs[-1]["seeds"] = sorted({be(raw, t - 0xA00 + 4 * k) for t, n in ((0x1370, 9), (0x16A0, 8)) for k in range(n)})

# Entries nothing branches to directly: the address the kernel hands a policy
# module to exit through, the taskset syscall entry, and where a module or the
# kernel starts over on a fresh stack (stack_reset below).
SEEDS = {"spurs_kernel1": [0x808], "spurs_kernel2": [0x838], "pm_taskset": [0xA70, 0xB48, 0xB64, 0x177C]}
RESET = {"spurs_kernel1": [0x808], "spurs_kernel2": [0x838], "pm_taskset": [0xB48, 0xB64, 0x177C]}
for p in progs: p["seeds"] = p.get("seeds", []) + SEEDS.get(p["name"], [])
progs[-1]["force"] = [0x33CC]        # `lqa $r5,0x1560; bi $r5`: a dispatch the lifter takes for a return

for m in re.finditer(b"JOBCRT Ver14", eboot):
    h = m.start() - 0x30; ea = h + ELF_DELTA; size = be(eboot, h + 0x3C)
    info = h + size + 0x10
    assert eboot[info:info + 16] == b"%SPURS JOB INFO%", hex(ea)
    # strings, shuffle masks and the SpuGUID section follow the last return
    raw_prog("job", f"job_{ea:06X}", ea, eboot[h:h + size], CANON, CANON,
             last_return(eboot[h:h + size], CANON, be(eboot, info + 16)))

for off, n in ((0x25500, 0x670), (0x25B80, 0x710)):         # taskset2 helpers, position independent
    raw = sre[off:off + n]
    raw_prog("job", f"ts2_{off:X}", LIBSRE + off, raw, CANON, CANON, last_return(raw, CANON))

for p in progs:                      # cases of a switch: named only by the compiler's table of distances
    if p["kind"] == "job":
        code = p["raw"][:p["ranges"][-1][1] - p["base"]]
        p["seeds"] = p.get("seeds", []) + sorted({v for _, _, t in switch_targets(
            list(disassemble_spu(code, p["base"])), code, p["base"]) for v in t})

    if p["kind"] in ("elf", "job"):
        p["seeds"] = p.get("seeds", []) + hidden_entries(p["raw"], p["base"])

NAMES = {0xE8EA00: "mp3_sampler", 0xEA7D80: "aux_master", 0xEC9D00: "pack_mp3", 0xEE7380: "synth_submix",
         0xEFC200: "core_plugins"}
for ea, raw in LJ.find_engine_modules(eboot):
    end = LJ.module_code_end(raw, ""); w = [i for i in range(0x30, end - 0x4000, 4)]
    if ea == 0xEFC200: end = min(end, last_return(raw, 0x4000, 0x43A0))     # strings from 0x83A0 on
    late = [h for h in hidden_entries(raw, 0x4000) if h >= end]
    if late:                       # the module's last routines go on, up to a `bi $r0` (here one that sets interrupts)
        end = next(o for o in range(late[-1], 0x4000 + len(raw), 4) if be(raw, o - 0x4000) & ~0xC0000 == 0x35000000) + 4
    add(name="audio_" + NAMES[ea], kind="audio", ea=ea, raw=raw, base=0x4000, entry=0x4000 + be(raw, 0x10),
        ranges=[(0x4030, end)], size=len(raw), seeds=[int(x, 0) for x in LJ.module_seeds(raw)] + hidden_entries(raw, 0x4000))


def lift(p):
    """Lift, then close what is left: code past the assumed end that something
    branches to, and runs of code reached only through indirect branches."""
    seeds, bad, r = set(p.get("seeds", [])), set(), None
    for _ in range(6):
        p["seeds"] = sorted(seeds - bad)
        r = lift_once(p)
        if "error" in r: return r
        limit, hi = p["base"] + len(p["raw"]), max(e for _, e in p["ranges"])
        far = [m for m in r["missing"] if hi <= m < limit]
        if far and p["kind"] in ("policy", "audio"):
            z = next((o for o in range(max(far) - p["base"], len(p["raw"]) - 3, 4)
                      if be(p["raw"], o) >> 21 == 0x1A8 or be(p["raw"], o) >> 23 == 0x064), -1)  # next bi or br
            if z >= 0: p["ranges"] = [(p["ranges"][0][0], p["base"] + z + 4)]; continue
        if r["words_at"]:                         # a seed that decodes data is no function
            new = {s for s in seeds - bad if any(s <= w < s + 0x400 for w in r["words_at"])}
            if new: bad |= new; continue
        new = set(r["gaps"]) - seeds
        if not new: break
        seeds |= new
    return r


def lift_once(p):
    d = f"{OUT}/{p['name']}"; os.makedirs(d, exist_ok=True); t = time.time()
    lo = min(a for a, _ in p["ranges"]); hi = max(e for _, e in p["ranges"])
    code = bytearray(p["raw"][:hi - p["base"]])
    if p["kind"] in ("policy", "job"): code[0:16] = p["raw"][0:16]
    elf = f"{d}/flat.elf"; open(elf, "wb").write(wrap(bytes(code), base=p["base"], entry=p["entry"]))
    funcs, _ = detect_functions(rd(elf), verbose=False)
    b = sorted({(max(s, a), min(e, z)) for s, e in funcs for a, z in p["ranges"] if max(s, a) < min(e, z)})
    open(f"{d}/code.bin", "wb").write(code)
    json.dump([dict(start=s, end=e) for s, e in b], open(f"{d}/functions.json", "w"))
    cmd = [sys.executable, f"{TOOLS}/spu_lifter.py", f"{d}/code.bin", "--base", hex(p["base"]),
           "--functions", f"{d}/functions.json", "--symbol-prefix", p["name"] + "_", "--merge-chunks",
           "--report", f"{d}/lift.json", "-o", d, "--source-name", "spu_recomp.c", "--header-name", "spu_recomp.h"]
    if p["kind"] in ("elf", "job"): cmd += ["--return-entries"]
    if p["kind"] == "job": cmd += ["--reloc"]
    seeds = [s for s in p.get("seeds", []) if any(a <= s < z for a, z in p["ranges"])]
    if p.get("force"): cmd += ["--force-indirect", ",".join(map(hex, p["force"]))]
    if seeds: cmd += ["--extra-funcs", ",".join(map(hex, seeds))]
    r = subprocess.run(cmd, capture_output=True, text=True); open(f"{d}/lift.log", "w").write(r.stdout + r.stderr)
    res = {k: p[k] for k in ("name", "kind", "id", "ea", "base", "entry", "size", "ranges")}
    if r.returncode: return dict(res, error=r.stderr[-400:])
    for f in ("spu_recomp.c", "spu_recomp.h"): debase_includes(f"{d}/{f}")
    j = json.load(open(f"{d}/lift.json")); starts = {s for s, _ in j["functions"]}
    words = lambda a, z: [o for o in range(a, z, 4) if be(code, o - p["base"]) not in (0, 0x00200000, 0x40200000)]
    text = [o for a, z in p["ranges"] for o in words(a, z)]
    cov = set()
    for s, e in j["functions"]: cov.update(range(s, e, 4))
    un = [o for o in text if o not in cov]; gaps = [o for k, o in enumerate(un) if not k or un[k - 1] < o - 8]
    if p["kind"] in ("policy", "job", "audio"): gaps = [g for g in gaps if g >= p["base"] + 0x60]
    src = rd(f"{d}/spu_recomp.c").decode("utf-8", "ignore")
    p["last"] = dict(gaps=gaps)
    return dict(res, gaps=gaps, words_at=sorted({int(x, 16) for x in re.findall(r'spu_unsupported\((0x[0-9A-F]+), "\.word"', src)}),
                code_end=hi, funcs=len(starts), unsupported=j["unsupported"], todo=src.count("/* TODO spu:"),
                missing=sorted((set(j["call_targets"]) | set(j["branch_targets"])) - starts),
                entry_ok=p["entry"] in starts, covered=round(100 * sum(o in cov for o in text) / max(1, len(text)), 1),
                secs=round(time.time() - t, 1))


# Offsets above CANON at which SPURS places jobs (seen on the SPU threads, work/tmp/reloc.py): nearly always 0xC00.
PLACED = {"job_CE4E00": (0xC00, 0x1C800)}


def regions(p):
    """The game's jobs a second time, as whole functions with registers in locals and the host's own single precision (spu_regions.py),
    one file for each place a job is loaded at; elsewhere the lifted code runs. Not the tasks: SPURS can suspend one inside a call and
    resume it without its host frames, and with them the locals of its callers."""
    n, d, out = p["name"], f"{OUT}/{p['name']}", []
    for f in os.listdir(d):
        if f.startswith("spu_regions_"): os.remove(f"{d}/{f}")
    for off in PLACED.get(n, (0xC00,)):
        c, j = f"{d}/spu_regions_{off:X}.c", f"{d}/spu_regions_{off:X}.json"
        cmd = [sys.executable, f"{TOOLS}/spu_regions.py", f"{d}/flat.elf", "--symbol-prefix", n + "_", "--placement", hex(off), "--header", "0x60", "-o", c, "--report", j]
        if p["seeds"]: cmd += ["--extra-funcs", ",".join("%X" % x for x in p["seeds"])]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode: return f"{n}: regions FAILED: {r.stderr[-300:]}"
        src = open(f"{d}/spu_recomp.c").read(); fs = [int(x, 16) for x in json.load(open(j))["functions"]]
        apply_native_hooks(f"{d}/spu_recomp.c", n + "_", [(x, f"{n}_p{off:X}_region_hook_{x:05X}") for x in fs
                                                          if f"void {n}_spu_func_{x:08X}(spu_context* ctx) {{" in src], quiet=True)
        out.append(r.stdout.strip().splitlines()[0].split(": ")[-1])
    return f"{n}: {out[0]}"


only = set(filter(None, A.only.split(",")))
with ThreadPoolExecutor(A.jobs) as ex: res = list(ex.map(lift, [p for p in progs if not only or p["name"] in only]))
for r in res:
    print("%-20s %-6s id=%d ea=0x%08X size=%-7d base=0x%X entry=0x%X" % tuple(r[k] for k in
          ("name", "kind", "id", "ea", "size", "base", "entry")),
          r.get("error") or "end=0x%X funcs=%d unsupported=%s todo=%d missing=%s entry_ok=%s covered=%s%% %ss" % tuple(
              r[k] for k in ("code_end", "funcs", "unsupported", "todo", "missing", "entry_ok", "covered", "secs")))
with ThreadPoolExecutor(A.jobs) as ex:
    for x in ex.map(regions, [p for p in progs if p["name"].startswith("job_") and (not only or p["name"] in only)]): print(x)
if only: sys.exit()
json.dump(res, open(f"{OUT}/manifest.json", "w"), indent=1)

L = ["/* GENERATED by port/tools/lift_spu.py. Holds firmware bytes: never commit. */",
     '#include "spu_workload.h"', "extern void spu_begin_image(int);",
     "extern void spu_overlay_register_source(uint32_t, int);",
     "extern void spu_overlay_register_region(uint32_t, uint32_t, int);",
     "extern void spu_overlay_register_region_reloc(uint32_t, uint32_t, uint32_t, int);",
     "extern void spu_taskset_register_task_elf(uint32_t, int, int);",
     "extern void spu_register_stack_reset_entry(uint32_t, int);", ""]
by = {p["name"]: p for p in progs}; tsk = by["pm_taskset"]["id"]
for p in progs:
    L += [f"extern void {p['name']}_spu_recomp_register(void);",
          f"extern void {p['name']}_spu_func_{p['entry']:08X}(spu_context*);"]
L += ["", "void sly4_spu_register_all(void)", "{"]
for p in progs:
    n, i, end = p["name"], p["id"], max(e for _, e in p["ranges"])
    L.append(f"    spu_begin_image({i}); {n}_spu_recomp_register();")
    for a in RESET.get(n, []): L.append(f"    spu_register_stack_reset_entry(0x{a:X}u, {i});")
    if p["kind"] in ("elf", "kernel"):
        for fp, s in ((p["fp"], ""), (p["tfp"], ".text")):
            L.append(f'    spu_workload_register_img(0x{fp:016X}ULL, {n}_spu_func_{p["entry"]:08X}, {i}, "{n}{s}");')
    if p["kind"] == "elf": L.append(f"    spu_taskset_register_task_elf(0x{p['ea']:08X}u, {i}, {tsk});")
    if p["kind"] == "policy": L.append(f"    spu_overlay_register_source(0x{p['ea']:08X}u, {i});")
    if p["kind"] == "job":
        L.append(f"    spu_overlay_register_region_reloc(0x{p['ea']:08X}u, 0x{end - CANON:X}u, 0x{CANON:X}u, {i});")
    if p["kind"] == "audio": L.append(f"    spu_overlay_register_region(0x{p['ea']:08X}u, 0x{end - 0x4000:X}u, {i});")
L += ["    spu_begin_image(0);", "}", ""]
t = by["pm_taskset"]["raw"]
L += ["const unsigned char g_taskset_policy_bytes[] = {",
      *(" " + ",".join(map(str, t[k:k + 24])) + "," for k in range(0, len(t), 24)), "};",
      f"const unsigned g_taskset_policy_size = {len(t)}u;", ""]
open(f"{OUT}/sly4_spu_register.c", "w").write("\n".join(L))
