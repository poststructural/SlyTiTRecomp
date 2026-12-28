"""Compile the port with the downloaded tools only, and put the game's program into the install folder.

The CMake options are those of port\\build.bat. Nothing of an installed Visual Studio or LLVM can come in:
the compiler and the linker get /winsysroot (so they look for no other headers or libraries), and every
program runs with a PATH of Windows' folders and our tools alone.

The clean environment follows the idea of tools/buildenv.py in infamous2-port (MIT licence, (c) 2026 Sami
Enazi); the portable Microsoft files follow Martins Mozeiko's portable-msvc.py (public domain).

    python setup\\build.py --root <dir> [--src <dir>] [--jobs N]
"""
import argparse
import hashlib
import os
import re
import shutil
import sys

import fetch_tools
from common import BAD_PC, Cancelled, Ctx, SetupError

MS_VERSION = "19.51"            # what clang-cl says it is compatible with: MSVC 14.51
EXE = "Sly4Recomp.exe"
IMAGE = "libsre_image.bin"      # read from beside the program (port/stubs.cpp)
NO_MEMORY = re.compile(r"out of memory|not enough (memory|storage)|paging file|std::bad_alloc|error 1455", re.I)
NINJA_LINE = re.compile(r"\[(\d+)/(\d+)\] (.*)")
KEEP_ENV = ("SystemRoot", "SystemDrive", "windir", "TEMP", "TMP", "ComSpec", "PATHEXT", "NUMBER_OF_PROCESSORS",
            "PROCESSOR_ARCHITECTURE", "PROCESSOR_IDENTIFIER", "USERPROFILE", "LOCALAPPDATA", "APPDATA")


def folders(ctx):
    """Everything the build reads."""
    return dict(port=os.path.join(ctx.src, "port"), ps3recomp=os.path.join(ctx.src, "ps3recomp"),
                sdl3=os.path.join(ctx.src, "third_party", "sdl3"), lifted=os.path.join(ctx.work, "lifted"),
                libsre=os.path.join(ctx.work, "lifted_libsre"), spu=os.path.join(ctx.work, "spu_lifted"),
                image=os.path.join(ctx.work, "libsre", IMAGE))


def inputs_hash(ctx):
    needed = dict(port="CMakeLists.txt", ps3recomp="CMakeLists.txt", sdl3=os.path.join("lib", "SDL3-static.lib"),
                  lifted="ppu_recomp.h", libsre="libsre_exports.inc", spu="sly4_spu_register.c", image="")
    where = folders(ctx)
    for name, file in needed.items():
        path = os.path.join(where[name], file) if file else where[name]
        if not os.path.isfile(path):
            raise SetupError("Some files the build needs are missing. Unpack the setup zip again, then start "
                             "setup again.", detail=f"missing: {path}")
    total = hashlib.sha256()
    for name, top in sorted(where.items()):
        if os.path.isfile(top):
            files = [top]
        else:
            files = []
            for folder, dirs, names in os.walk(top):
                dirs[:] = sorted(d for d in dirs if d != "__pycache__")
                files += [os.path.join(folder, n) for n in sorted(names) if not n.endswith(".log")]
        for path in files:
            ctx.check()
            total.update(f"{name}/{os.path.relpath(path, top)}\0".encode("utf-8", "surrogatepass"))
            with open(path, "rb") as f:
                total.update(hashlib.file_digest(f, "sha256").digest())
    return total.hexdigest()


def environment(tools):
    env = {k: os.environ[k] for k in KEEP_ENV if k in os.environ}
    system = os.path.join(os.environ["SystemRoot"], "System32")
    env["PATH"] = os.pathsep.join([tools["llvm"], os.path.dirname(tools["cmake"]), os.path.dirname(tools["ninja"]),
                                   system, os.environ["SystemRoot"], os.path.join(system, "Wbem")])
    return env


def _q(path):
    """A path inside a quoted CMake string."""
    return path.replace("\\", "/").replace('"', '\\"').replace("$", "\\$")


def toolchain(tools):
    llvm = _q(tools["llvm"])
    root = _q(tools["sysroot"])
    flags = f'/winsysroot \\"{root}\\" /clang:-fms-compatibility-version={MS_VERSION}'
    lines = [f'set({var} "{llvm}/{exe}.exe")' for var, exe in (
        ("CMAKE_C_COMPILER", "clang-cl"), ("CMAKE_CXX_COMPILER", "clang-cl"), ("CMAKE_LINKER", "lld-link"),
        ("CMAKE_AR", "llvm-lib"), ("CMAKE_RC_COMPILER", "llvm-rc"), ("CMAKE_MT", "llvm-mt"))]
    lines += [f'set(CMAKE_C_FLAGS_INIT "{flags}")', f'set(CMAKE_CXX_FLAGS_INIT "{flags}")',
              f'set(CMAKE_EXE_LINKER_FLAGS_INIT "\\"/winsysroot:{root}\\"")']
    # find_package must not look around the PC
    lines += [f"set({v} OFF)" for v in (
        "CMAKE_FIND_USE_CMAKE_SYSTEM_PATH", "CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH",
        "CMAKE_FIND_USE_PACKAGE_REGISTRY", "CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY")]
    lines.append("set(CMAKE_DISABLE_FIND_PACKAGE_ZLIB ON)")
    return "\n".join(lines) + "\n"


def configure_command(ctx, tools, build, chain):
    where = folders(ctx)
    options = dict(CMAKE_TOOLCHAIN_FILE=chain, CMAKE_MAKE_PROGRAM=tools["ninja"], CMAKE_BUILD_TYPE="Release",
                   PS3RECOMP_DIR=where["ps3recomp"], PS3RECOMP_X86_LEVEL="x86-64-v3", RECOMP_DIR=where["lifted"],
                   LIBSRE_DIR=where["libsre"], LIBSRE_IMAGE=where["image"], PS3RECOMP_PAD_SDL3="ON",
                   PS3RECOMP_SDL3_STATIC="ON", SDL3_DIR=os.path.join(where["sdl3"], "cmake"), SPU_DIR=where["spu"],
                   Python3_EXECUTABLE=ctx.py)
    return [tools["cmake"], "-S", where["port"], "-B", build, "-G", "Ninja"] + \
           [f"-D{k}={v.replace(os.sep, '/')}" for k, v in options.items()]


class Progress:
    """ninja's [n/m] lines, with the big generated files counted by their size."""
    SMALL = 20000

    def __init__(self, ctx):
        self.ctx, self.done, self.no_memory = ctx, 0, False
        self.sizes = {}
        where = folders(ctx)
        for top in (where["lifted"], where["libsre"], where["spu"]):
            for folder, _, names in os.walk(top):
                for n in names:
                    if n.endswith((".c", ".cpp")):
                        key = os.path.basename(folder) + "/" + n
                        self.sizes[key] = os.path.getsize(os.path.join(folder, n))

    def line(self, text):
        if NO_MEMORY.search(text):
            self.no_memory = True
        m = NINJA_LINE.match(text)
        if not m:
            return self.ctx.check()
        n, total, what = int(m[1]), int(m[2]), m[3]
        fraction = n / total
        if total > len(self.sizes) + 100:           # a whole build, not the rest of one
            key = "/".join(what.removesuffix(".obj").replace("\\", "/").split("/")[-2:])
            self.done += self.sizes.get(key, self.SMALL)
            fraction = self.done / (sum(self.sizes.values()) + (total - len(self.sizes)) * self.SMALL)
        self.ctx.progress(0.02 + 0.96 * min(fraction, 1), f"Building the game: {n} of {total}")


def compile_game(ctx, tools, build, env):
    jobs = ctx.jobs
    while True:
        progress = Progress(ctx)
        ctx.say(f"Building the game, {jobs} at a time. This takes a while.")
        code = ctx.run([tools["ninja"], "-C", build, "-j", jobs], "build.log", env=env, line=progress.line, ok=None)
        if code == 0:
            return
        if not progress.no_memory or jobs <= 1 or jobs < ctx.jobs:
            break
        jobs = max(1, jobs // 2)
        ctx.say(f"The PC ran short of memory. Trying again with {jobs} at a time. "
                "Closing other programs helps.")
    log = os.path.join(ctx.logs, "build.log")
    if progress.no_memory:
        raise SetupError("The PC ran out of memory while building the game. Close other programs and start "
                         f"setup again; it carries on from here. The log is {log}", BAD_PC)
    raise SetupError("Building the game failed. Start setup again. If it fails again, send this log to whoever "
                     f"gave you setup: {log}")


def install(ctx, build):
    """The program and what it needs beside it, each under a temporary name first; the program last."""
    placed = []
    for source in (os.path.join(build, IMAGE), os.path.join(build, EXE)):
        target = os.path.join(ctx.root, os.path.basename(source))
        try:
            shutil.copyfile(source, target + ".new")
            os.replace(target + ".new", target)
        except PermissionError as e:
            raise SetupError("A file of the game is in use. Close the game, then start setup again.", detail=str(e))
        placed.append(target)
    return placed


def run(ctx):
    ctx.step = "build"
    tools = fetch_tools.paths(ctx)
    for name in ("cmake", "ninja"):
        if not os.path.isfile(tools[name]):
            raise SetupError("The build tools are not there yet. Start setup again so it can get them.",
                             detail=tools[name])
    ctx.progress(0, "Checking what has to be built.")
    chain_text = toolchain(tools)
    build = os.path.join(ctx.work, "build")
    chain = os.path.join(ctx.work, "toolchain.cmake")
    command = configure_command(ctx, tools, build, chain)
    setup_key = hashlib.sha256((chain_text + repr(command) + repr(fetch_tools.keys())).encode()).hexdigest()
    key = [setup_key, inputs_hash(ctx)]
    if ctx.done("build", key):
        return ctx.progress(1)
    ctx.need_space(5, "Building the game")

    # another tool or another folder: CMake's cache would keep the old paths
    stamp = os.path.join(build, "setup-key.txt")
    try:
        with open(stamp, encoding="ascii") as f:
            same = f.read() == setup_key
    except OSError:
        same = False
    if not same and os.path.isdir(build):
        shutil.rmtree(build)
    os.makedirs(build, exist_ok=True)
    with open(chain, "w", encoding="utf-8") as f:
        f.write(chain_text)
    with open(stamp, "w", encoding="ascii") as f:
        f.write(setup_key)

    env = environment(tools)
    ctx.say("Preparing the build.")
    ctx.run(command, "build.log", env=env)
    compile_game(ctx, tools, build, env)
    ctx.mark("build", key, install(ctx, build))
    ctx.progress(1, "The game is built.")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--src")
    ap.add_argument("--jobs", type=int)
    a = ap.parse_args()
    ctx = Ctx(a.root, src=a.src, jobs=a.jobs, emit=fetch_tools.show)
    try:
        run(ctx)
    except SetupError as e:
        ctx.log(f"{e.message} {e.detail}")
        print(e.message)
        return e.code
    except (Cancelled, KeyboardInterrupt):
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
