"""Turn the player's decrypted game program and firmware module into C/C++ source.

Reads  work/elf/EBOOT.elf and work/fw/libsre.prx.
Writes work/loader, functions.json, lifted, spu_images, spu_libsre, libsre,
lifted_libsre and spu_lifted.

Two chains run side by side: the game's own code, and everything that needs
libsre or the small processors (SPU). Each part is built as <name>.tmp and renamed.
"""
import argparse
import ast
import hashlib
import json
import os
import re
import shutil
import struct
import sys
import threading
import time

from common import BAD_FILES, CANCELLED, OK, Cancelled, Ctx, SetupError, sha256

# The US version (NPUA80875) of the game, and libsre of PS3 firmware 4.93.
EBOOT_SHA = "9127949d5880ab188e285a2b7f771efa705231d8f7dda73c94eb0905cee69c27"
LIBSRE_SHA = "9e7ee6edc99b1d372686cf927b883b18f19ed4d32d1faf35e214cca4ae0737b6"

LIBSRE_BASE = 0x30000000
LIBSRE_TOC = 0x30039AB0
LIBSRE_CODE_END = 0x3001DB18
# lift_spu.py cuts SPU programs out of the libsre image at these fixed places.
LIBSRE_SPU_PARTS = ((0x21480, 0x2200), (0x23680, 0x1E40), (0x26300, 0x3E30), (0x2A180, 0x3E30),
                    (0x25500, 0x670), (0x25B80, 0x710))
LIBSRE_SPU_SHA = "c4917291ee948d0fc5bfd96b5f240b93a2858a666e771b5c3fe5602d4048e991"

PPU_ARGS = ["--code-end", "0xABF680"]
SRE_ARGS = ["--raw", "--base", hex(LIBSRE_BASE), "--toc", f"0x{LIBSRE_TOC:08X}",
            "--code-end", f"0x{LIBSRE_CODE_END:08X}", "--symbol-prefix", "libsre_",
            "--header-name", "libsre_recomp.h", "--source-name", "libsre_recomp.c"]

# Raise when the work done in this file itself changes, so finished parts are redone.
RECIPE = 1
SPU_PROGRAMS, SPU_JOBS = 43, 25
# Rough seconds each part takes, for the progress bar.
WEIGHTS = {"loader": 1, "functions": 20, "lifted": 55, "spu_images": 1, "spu_libsre": 1,
           "libsre": 1, "lifted_libsre": 2, "spu_lifted": 100}

WRONG_GAME = ("This game program is not from the US version (NPUA80875), the only one that works. "
              "Pick the US game package and start setup again.")
WRONG_FIRMWARE = "This firmware file does not fit. Use PS3 firmware 4.93 and start setup again."


def hooks(path):
    """The functions the port replaces, from port/hooks.txt: one address a line, # starts a comment."""
    try:
        with open(path, encoding="utf-8") as f:
            lines = [x.split("#")[0].strip() for x in f]
        found = [f"0x{int(x, 16):X}" for x in lines if x]
    except (OSError, ValueError) as e:
        raise SetupError("The setup folder is incomplete. Unzip the download again.", detail=f"{path}: {e}") from e
    if not found:
        raise SetupError("The setup folder is incomplete. Unzip the download again.", detail=f"{path} is empty")
    return [x for address in found for x in ("--hook", address)]


def libsre_stubs(image, imports):
    """The table of libsre's own imports, from the stubs in its relocated image.

    Each stub is eight instructions ending in bctr; anything else means this is not the
    module the recipe was made for (ValueError)."""
    out = []
    for library, entries in imports.items():
        for nid, stub in entries.items():
            at = int(stub, 16) - LIBSRE_BASE
            if not 0 <= at <= len(image) - 32 or struct.unpack_from(">8I", image, at)[7] != 0x4E800420:
                raise ValueError(f"no import stub at {stub}")
            out.append({"library": library, "nid": nid.lower(), "stub": hex(int(stub, 16))})
    return out


def check_libsre(image, toc, stubs):
    """For a libsre that is not the tested one: does it fit the fixed addresses? (ValueError)"""
    if toc != LIBSRE_TOC:
        raise ValueError(f"TOC is 0x{toc:08X}")
    # The stubs are the last code in the module, so they show where its code ends.
    end = max((int(s["stub"], 16) + 32 for s in stubs), default=0)
    if end != LIBSRE_CODE_END:
        raise ValueError(f"code ends at 0x{end:08X}")
    parts = b"".join(image[o:o + n] for o, n in LIBSRE_SPU_PARTS)
    if hashlib.sha256(parts).hexdigest() != LIBSRE_SPU_SHA:
        raise ValueError("the SPU programs differ")


def local_imports(script, folders):
    """`script` and every module it imports, directly or not, that lives in `folders`."""
    seen, todo = [], [script]
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.append(path)
        with open(path, encoding="utf-8") as f:
            tree = ast.parse(f.read())
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                names = [a.name for a in node.names]
            elif isinstance(node, ast.ImportFrom):
                names = [node.module or ""]
            else:
                continue
            for name in names:
                for folder in folders:
                    found = os.path.join(folder, name.split(".")[0] + ".py")
                    if os.path.isfile(found):
                        todo.append(found)
                        break
    return sorted(seen)


def part_key(inputs, tools, args=()):
    """Changes when an input file, a tool script or an argument does."""
    return {"recipe": RECIPE, "args": list(args),
            "inputs": [[os.path.basename(p), sha256(p)] for p in inputs],
            "tools": [[os.path.basename(p), sha256(p)] for p in tools]}


def _retry(action, path):
    # A virus scanner can hold a new or just closed file for a moment.
    for _ in range(20):
        try:
            return action()
        except FileNotFoundError:
            raise
        except OSError:
            time.sleep(0.5)
    raise SetupError(f"Setup could not replace {path}. Close other programs that use it and "
                     "start setup again.")


def _remove(path):
    if os.path.isdir(path):
        _retry(lambda: shutil.rmtree(path), path)
    elif os.path.exists(path):
        _retry(lambda: os.remove(path), path)


def _files(path):
    if os.path.isfile(path):
        return [path]
    return [os.path.join(d, f) for d, _, names in os.walk(path) for f in names]


class _Translation:
    def __init__(self, ctx):
        self.ctx = ctx
        self.lock = threading.Lock()                # ctx.done and ctx.mark share one file
        self.done = dict.fromkeys(WEIGHTS, 0.0)
        self.building = {}
        self.ps3 = os.path.join(ctx.src, "ps3recomp", "tools")
        self.port = os.path.join(ctx.src, "port", "tools")
        self.eboot = self.at("elf", "EBOOT.elf")
        self.prx = self.at("fw", "libsre.prx")
        # The user's own settings for these tools would change what they write.
        self.env = {k: v for k, v in os.environ.items()
                    if not k.upper().startswith(("PPU_", "LBP_", "JT_", "PYTHON"))}
        # UTF-8, or the tools fail on some Windows languages and in folders with other letters.
        self.env.update(PYTHONUTF8="1", PYTHONDONTWRITEBYTECODE="1")

    def at(self, *names):
        return os.path.join(self.ctx.work, *names)

    def run_tool(self, part, script, args, folder=None, line=None):
        folder = folder or self.ps3
        self.ctx.run([self.ctx.py, "-u", os.path.join(folder, script), *args],
                     f"translate-{part}.log", cwd=self.ctx.work, env=self.env, line=line)

    def part(self, name, output, inputs, scripts, build, args=()):
        """Make work/<output> with build(tmp_path), unless it is there and nothing changed."""
        self.ctx.check()
        final, mark = self.at(output), "translate-" + name
        tools = sorted({p for s in scripts for p in local_imports(s, [os.path.dirname(s), self.ps3])})
        key = part_key(inputs, tools, args)
        with self.lock:
            if self.ctx.done(mark, key):
                self.done[name] = 1.0
                return
            self.ctx.mark(mark, None, [])
        self.ctx.need_space(1, "Translating the game's code")
        self.ctx.log(f"{name}: making {output}")
        tmp = final + ".tmp"
        _remove(tmp)
        self.building[name] = tmp
        build(tmp)
        _remove(final)
        _retry(lambda: os.replace(tmp, final), final)
        with self.lock:
            self.ctx.mark(mark, key, _files(final))
        self.building.pop(name)
        self.done[name] = 1.0

    # the game's own code --------------------------------------------------
    def game_chain(self, jobs):
        loaded = self.at("loader", "EBOOT.functions.json")
        imports = self.at("loader", "EBOOT.imports.json")
        functions = self.at("functions.json")

        self.part("loader", "loader", [self.eboot], [os.path.join(self.ps3, "ppu_loader.py")],
                  lambda tmp: self.run_tool("loader", "ppu_loader.py", [self.eboot, "-o", tmp]))
        self.part("functions", "functions.json", [self.eboot, loaded],
                  [os.path.join(self.ps3, "find_functions.py")],
                  lambda tmp: self.run_tool("functions", "find_functions.py",
                                            [self.eboot, "--seed-json", loaded, "-o", tmp]))

        def line(text):
            m = re.search(r"lifted \d+/\d+ functions \((\d+)%\)", text)
            if m:
                self.done["lifted"] = 0.35 * int(m[1]) / 100
            elif "Mid-function pass" in text:
                self.done["lifted"] = min(0.55, max(self.done["lifted"], 0.35) + 0.03)
            elif m := re.search(r"wrote ppu_recomp_(\d+)", text):
                self.done["lifted"] = min(0.99, 0.6 + 0.04 * int(m[1]))

        args = PPU_ARGS + hooks(os.path.join(os.path.dirname(self.port), "hooks.txt"))
        self.part("lifted", "lifted", [self.eboot, functions, imports],
                  [os.path.join(self.ps3, "ppu_lifter.py")],
                  lambda tmp: self.run_tool("lifted", "ppu_lifter.py",
                                            [self.eboot, "--functions", functions, "--hle-stubs", imports,
                                             *args, "--jobs", jobs, "--output", tmp], line=line),
                  args)

    # libsre and the SPU programs -------------------------------------------
    def spu_images(self, name, source):
        self.part(name, name, [source], [os.path.join(self.ps3, "extract_spu_images.py")],
                  lambda tmp: self.run_tool(name, "extract_spu_images.py", [source, "-o", tmp]))

    def make_libsre(self, tmp):
        known = sha256(self.prx) == LIBSRE_SHA
        try:
            self.run_tool("libsre", "lift_prx.py", [self.prx, "--base", hex(LIBSRE_BASE), "--output", tmp])
            read = lambda n: open(os.path.join(tmp, n), "rb").read()
            image = read("libsre_image.bin")
            stubs = libsre_stubs(image, json.loads(read("libsre_imports.json")))
            if not known:
                check_libsre(image, int(json.loads(read("libsre_exports.json"))["toc"], 16), stubs)
                self.ctx.log("libsre differs from the tested one but its layout fits")
        except (ValueError, KeyError, struct.error, SetupError) as e:
            if known:
                raise
            raise SetupError(WRONG_FIRMWARE, BAD_FILES, detail=str(e)) from e
        with open(os.path.join(tmp, "libsre_hle_stubs.json"), "w") as f:
            json.dump(stubs, f, indent=1)

    def make_lifted_libsre(self, tmp, jobs):
        sre = lambda n: self.at("libsre", n)
        self.run_tool("lifted_libsre", "ppu_lifter.py",
                      [sre("libsre_image.bin"), "--functions", sre("libsre_functions.json"),
                       "--hle-stubs", sre("libsre_hle_stubs.json"), *SRE_ARGS, "--jobs", jobs,
                       "--output", tmp])
        self.run_tool("lifted_libsre", "gen_libsre_exports.py",
                      [sre("libsre_exports.json"), os.path.join(tmp, "libsre_exports.inc")], self.port)

    def make_spu_lifted(self, tmp, jobs):
        failed = []
        self.run_tool("spu_lifted", "lift_spu.py",
                      ["--ps3recomp", os.path.dirname(self.ps3), "--work", self.ctx.work,
                       "--out", tmp, "--jobs", jobs], self.port,
                      line=lambda t: "FAILED" in t and failed.append(t))
        # lift_spu.py exits with 0 even when a program could not be translated.
        with open(os.path.join(tmp, "manifest.json"), encoding="utf-8") as f:
            made = json.load(f)
        failed += [f"{p['name']}: {p['error']}" for p in made if "error" in p]
        if failed or len(made) != SPU_PROGRAMS:
            raise SetupError("Part of the game's code could not be translated. The log is "
                             + os.path.join(self.ctx.logs, "translate-spu_lifted.log"),
                             detail="; ".join(failed) or f"{len(made)} programs")

    def spu_chain(self, jobs):
        self.part("libsre", "libsre", [self.prx], [os.path.join(self.ps3, "lift_prx.py")],
                  self.make_libsre, [LIBSRE_SHA])
        self.spu_images("spu_images", self.eboot)
        self.spu_images("spu_libsre", self.prx)
        sre = [self.at("libsre", "libsre_" + n)
               for n in ("image.bin", "functions.json", "hle_stubs.json", "exports.json")]
        self.part("lifted_libsre", "lifted_libsre", sre,
                  [os.path.join(self.ps3, "ppu_lifter.py"), os.path.join(self.port, "gen_libsre_exports.py")],
                  lambda tmp: self.make_lifted_libsre(tmp, jobs), SRE_ARGS)
        images = sorted(_files(self.at("spu_images"))) + sorted(_files(self.at("spu_libsre")))
        self.part("spu_lifted", "spu_lifted", [self.eboot, sre[0], *images],
                  [os.path.join(self.port, "lift_spu.py"),
                   *(os.path.join(self.ps3, n) for n in ("spu_lifter.py", "spu_regions.py"))],
                  lambda tmp: self.make_spu_lifted(tmp, jobs))

    # ----------------------------------------------------------------------
    def fraction(self):
        # lift_spu.py says nothing while it works, so count the files it has made.
        tmp = self.building.get("spu_lifted")
        if tmp and os.path.isdir(tmp):
            names = [n for d, _, files in os.walk(tmp) for n in files]
            lifted = min(1.0, names.count("lift.json") / SPU_PROGRAMS)
            regions = sum(n.startswith("spu_regions_") and n.endswith(".json") for n in names)
            self.done["spu_lifted"] = min(0.99, 0.8 * lifted + 0.2 * min(1.0, regions / SPU_JOBS))
        return sum(WEIGHTS[n] * f for n, f in self.done.items()) / sum(WEIGHTS.values())


def check_inputs(ctx, eboot, prx):
    if not os.path.isfile(eboot):
        raise SetupError("The game program has not been unpacked yet. Start setup again.", detail=eboot)
    if not os.path.isfile(prx):
        raise SetupError("The firmware module has not been unpacked yet. Start setup again.", detail=prx)
    if sha256(eboot) != EBOOT_SHA:
        raise SetupError(WRONG_GAME, BAD_FILES)
    with open(prx, "rb") as f:
        head = f.read(20)
    if head[:6] != b"\x7fELF\x02\x02" or head[18:20] != b"\x00\x15":
        raise SetupError(WRONG_FIRMWARE, BAD_FILES, detail="libsre.prx is not a PPC64 module")


def run(ctx):
    ctx.step = ctx.step or "translate"
    t = _Translation(ctx)
    check_inputs(ctx, t.eboot, t.prx)
    for folder, names in ((t.ps3, ("ppu_loader.py", "find_functions.py", "ppu_lifter.py", "lift_prx.py",
                                   "extract_spu_images.py", "spu_lifter.py", "spu_regions.py")),
                          (t.port, ("gen_libsre_exports.py", "lift_spu.py"))):
        if not all(os.path.isfile(os.path.join(folder, n)) for n in names):
            raise SetupError("The setup folder is incomplete. Unzip the download again.", detail=folder)
    ctx.say("Translating the game's code")

    errors = []

    def guard(*chains):
        try:
            for chain, jobs in chains:
                chain(jobs)
        except BaseException as e:
            errors.append(e)

    jobs = max(1, ctx.jobs)
    spu_jobs = (jobs + 1) // 2 if jobs > 1 else 1   # the SPU side takes longer
    if jobs == 1:
        groups = [((t.game_chain, 1), (t.spu_chain, 1))]
    else:
        groups = [((t.game_chain, jobs - spu_jobs),), ((t.spu_chain, spu_jobs),)]
    threads = [threading.Thread(target=guard, args=g) for g in groups]
    for thread in threads:
        thread.start()
    try:
        while any(thread.is_alive() for thread in threads):
            ctx.progress(min(0.99, t.fraction()))
            time.sleep(0.2)
    except BaseException:
        ctx.cancel()                                # ends the programs the threads are waiting for
        raise
    finally:
        for thread in threads:
            thread.join()
    if errors:
        # A real failure says more than the other chain's Cancelled.
        raise sorted(errors, key=lambda e: isinstance(e, Cancelled))[0]
    ctx.progress(1)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Translate the game's code (for testing).")
    ap.add_argument("--root", required=True)
    ap.add_argument("--src")
    ap.add_argument("--jobs", type=int)
    a = ap.parse_args(argv)
    sys.stdout.reconfigure(errors="replace")

    def show(event):
        if event["type"] == "progress":
            print(f"{event['fraction']:4.0%}", flush=True)
        else:
            print(event["text"], flush=True)

    ctx = Ctx(a.root, src=a.src, jobs=a.jobs, emit=show)
    start = time.monotonic()
    try:
        run(ctx)
    except SetupError as e:
        ctx.log(f"{e.message} {e.detail}")
        print(e.message)
        return e.code
    except (Cancelled, KeyboardInterrupt):
        print("Stopped. Start setup again to carry on.")
        return CANCELLED
    print(f"done in {time.monotonic() - start:.0f} s")
    return OK


if __name__ == "__main__":
    sys.exit(main())
