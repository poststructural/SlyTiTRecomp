"""The build tools, downloaded into setup-work\\tools: no installer, no admin, no PATH or registry changes.

  tools\\cmake       CMake, Kitware's zip
  tools\\ninja       Ninja
  tools\\llvm        clang-cl, lld-link and the few tools beside them, out of LLVM's archive
  tools\\winsysroot  Microsoft's C++ headers and libraries and the Windows SDK, laid out for /winsysroot
  tools\\redist      Microsoft's C++ runtime DLLs, for RPCS3 on a PC without them

Adapted from tools/fetch_tools.py of infamous2-port (MIT licence, (c) 2026 Sami Enazi), whose way of
getting Microsoft's files follows Martins Mozeiko's portable-msvc.py (public domain).

The Microsoft parts are under the Visual Studio Build Tools licence and are fetched only when the
player has accepted it. Every file is checked against a SHA-256, pinned here or in the manifest of
Microsoft's that is itself pinned here.

    python setup\\fetch_tools.py --root <dir> --accept-build-tools-licence
"""
import argparse
import hashlib
import http.client
import json
import os
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile

from common import BELOW_NORMAL, NO_NETWORK, NO_WINDOW, Cancelled, Ctx, SetupError, sha256

LICENCE_URL = "https://go.microsoft.com/fwlink/?LinkId=2179911"
AGENT = {"User-Agent": "setup-downloader/1.0"}
WAIT = 3            # seconds between tries, times the number of the try
GITHUB = "https://github.com/"

CMAKE = dict(name="CMake", file="cmake-3.31.12-windows-x86_64.zip", size=46666397,
             sha="0c4baa40f28b3f8225eb3fdf6946c987b4fe901403b4eaf2fbbd9378100aaa0c",
             url=GITHUB + "Kitware/CMake/releases/download/v3.31.12/cmake-3.31.12-windows-x86_64.zip")
NINJA = dict(name="Ninja", file="ninja-1.13.2-win.zip", size=291570,
             sha="07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65",
             url=GITHUB + "ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip")
LLVM = dict(name="LLVM", file="clang+llvm-23.1.3-x86_64-pc-windows-msvc.tar.xz", size=901331280,
            sha="9ee6a2192fbb30c776415af529927f76ca6b5d1d55699bb1315f9878e610b5b8",
            url=GITHUB + "llvm/llvm-project/releases/download/llvmorg-23.1.3/"
                         "clang%2Bllvm-23.1.3-x86_64-pc-windows-msvc.tar.xz")
LLVM_EXES = ("clang-cl", "lld-link", "llvm-lib", "llvm-ar", "llvm-ranlib", "llvm-mt", "llvm-rc")

# Visual Studio 2026 18.13.2's package list. The hash is of the file as served: the one in the channel
# file that names it does not match it.
MANIFEST = dict(name="Microsoft's file list", file="VisualStudio.vsman", size=18824106,
                sha="3f82f14d31c63915cdf1e3caee5c562bb937727423e0d557abe52594addfc29f",
                url="https://download.visualstudio.microsoft.com/download/pr/9c7f87fc-cb71-46b9-8031-d25fdb20ff5a/"
                    "f20d9f1ee37641a79e4ae049ae4fbb8727d65aee2837e5609caf84623d8bb70f/VisualStudio.vsman")
MSVC = "14.51"
MSVC_PARTS = ("crt.headers.base", "crt.x64.desktop.base", "crt.x64.store.base", "crt.redist.x64.base")
SDK = "26100"
SDK_MSIS = ("Windows SDK for Windows Store Apps Headers", "Windows SDK for Windows Store Apps Headers OnecoreUap",
            "Windows SDK for Windows Store Apps Libs", "Universal CRT Headers Libraries and Sources",
            "Windows SDK Desktop Libs x64", "Windows SDK Desktop Headers x86", "Windows SDK Desktop Headers x64",
            "Windows SDK OnecoreUap Headers x86", "Windows SDK OnecoreUap Headers x64")
MS_ESTIMATE = 300 * 1000000     # for the progress bar, until the file list says
REDIST_DLLS = ("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll",
               "msvcp140_2.dll")

RPCS3 = dict(name="RPCS3", file="rpcs3-v0.0.44-20783-127867be_win64_msvc.7z", size=36659823,
             sha="86704603ad1889da591bed5cfa05b57631681e931db2b3482f176e7be6fde79d",
             url=GITHUB + "RPCS3/rpcs3-binaries-win/releases/download/"
                          "build-127867be7ace3eb40b2bdc0ac0b2e75bfedce18b/"
                          "rpcs3-v0.0.44-20783-127867be_win64_msvc.7z")


def paths(ctx):
    """Where the tools are once run(ctx) has finished."""
    t = ctx.tools
    return dict(cmake=os.path.join(t, "cmake", "bin", "cmake.exe"), ninja=os.path.join(t, "ninja", "ninja.exe"),
                llvm=os.path.join(t, "llvm", "bin"), sysroot=os.path.join(t, "winsysroot"),
                redist=os.path.join(t, "redist"), msvc_version=MSVC)


def keys():
    """Changes whenever a tool does."""
    return [CMAKE["sha"], NINJA["sha"], LLVM["sha"], MANIFEST["sha"], MSVC, SDK]


class Meter:
    """One fraction and speed over everything a run downloads."""
    SHARE = 0.85        # of the bar; unpacking LLVM, the last thing, gets the rest

    def __init__(self, ctx, total):
        self.ctx, self.total, self.done = ctx, max(total, 1), 0
        self.mark, self.marked, self.speed = time.monotonic(), 0, 0.0

    def add(self, n, label, have, size):
        self.done += n
        now = time.monotonic()
        if now - self.mark >= 1:
            self.speed = (self.done - self.marked) / (now - self.mark)
            self.mark, self.marked = now, self.done
        speed = f" at {self.speed / 1e6:.1f} MB/s" if self.speed > 0 else ""
        self.ctx.progress(self.SHARE * self.done / self.total,
                          f"Downloading {label}: {have / 1e6:.0f} of {size / 1e6:.0f} MB{speed}")

    def show(self, text):
        self.ctx.say(text)
        self.ctx.progress(self.SHARE * self.done / self.total, text)


def retry_os(fn, *args):
    """A virus scanner holds a file that was just written for a moment, and Windows says "Access is denied"."""
    for i in range(60):
        try:
            return fn(*args)
        except OSError as e:
            if i == 59 or getattr(e, "winerror", None) not in (5, 32):
                raise
            time.sleep(0.5)


def _remove(path):
    if os.path.isdir(path):
        retry_os(shutil.rmtree, path)
    elif os.path.exists(path):
        retry_os(os.remove, path)


def download(ctx, item, folder, meter=None):
    """item -> folder/item['file'], resumed if part of it is there, under that name only when its hash is right."""
    meter = meter or Meter(ctx, item["size"])
    os.makedirs(folder, exist_ok=True)
    dest = os.path.join(folder, item["file"])
    size, label = item["size"], item["name"]
    if os.path.isfile(dest):
        if sha256(dest) == item["sha"]:
            meter.add(size, label, size, size)
            return dest
        os.remove(dest)
    part = dest + ".part"
    total = None            # what the server says; Microsoft's list gets some sizes slightly wrong
    best = counted = tries = wrong = 0
    while True:
        ctx.check()
        have = os.path.getsize(part) if os.path.exists(part) else 0
        error = None
        try:
            if total is None or have < total:
                headers = dict(AGENT, **({"Range": f"bytes={have}-"} if have else {}))
                with urllib.request.urlopen(urllib.request.Request(item["url"], headers=headers), timeout=60) as r:
                    if have and r.status != 206:                  # no ranges here: from the start
                        have = 0
                    length = r.headers.get("Content-Length")
                    total = have + int(length) if length else size
                    meter.add(have - counted, label, have, total)
                    counted = have
                    with open(part, "ab" if have else "wb") as f:
                        # read1: what has arrived is kept at once, so a cut connection loses nothing
                        while have <= total and (block := r.read1(1 << 20)):
                            f.write(block)
                            have += len(block)
                            counted += len(block)
                            meter.add(len(block), label, have, total)
                if have < total:
                    error = OSError(f"stopped after {have} of {total} bytes")
        except urllib.error.HTTPError as e:
            e.close()
            if e.code != 416:                                     # 416: there is nothing left to ask for
                if 400 <= e.code < 500 and e.code not in (408, 429):
                    raise SetupError(f"{label} is no longer where setup looks for it (error {e.code}). "
                                     "Get a newer version of setup.", detail=item["url"])
                error = e
        except (OSError, http.client.HTTPException) as e:
            error = e
        if error is None:
            if os.path.isfile(part) and sha256(part) == item["sha"]:
                retry_os(os.replace, part, dest)
                return dest
            _remove(part)
            total, best = None, 0
            wrong += 1
            ctx.log(f"{label}: wrong contents")
            if wrong >= 2:
                raise SetupError(f"The download of {label} did not arrive intact, so it was refused. "
                                 "Start setup again. If it happens again, try another internet connection.",
                                 detail=item["url"])
            continue
        tries = 1 if have > best else tries + 1                   # only tries that bring nothing count
        best = max(best, have)
        ctx.log(f"{label}: {error}")
        if tries >= 5:
            raise SetupError(f"Could not download {label}. Check your internet connection and start setup "
                             "again; it carries on from here.", NO_NETWORK, detail=f"{item['url']}: {error}")
        time.sleep(WAIT * tries)


# ---------------------------------------------------------------- CMake, Ninja, LLVM

def _unzip(archive, into, strip=0, keep=lambda name: True):
    with zipfile.ZipFile(archive) as z:
        for info in z.infolist():
            parts = urllib.parse.unquote(info.filename).split("/")[strip:]
            if info.is_dir() or not parts or ".." in parts or ":" in "".join(parts) or not keep("/".join(parts)):
                continue
            out = os.path.join(into, *parts)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with z.open(info) as src, open(out, "wb") as dst:
                shutil.copyfileobj(src, dst, 1 << 20)


def _llvm_wanted(name):
    if name in {f"bin/{x}.exe" for x in LLVM_EXES}:
        return True
    return name.startswith("lib/clang/") and ("/include/" in name or name.endswith("/clang_rt.builtins-x86_64.lib"))


class _Counted:
    def __init__(self, f):
        self.f, self.n = f, 0

    def read(self, size=-1):
        b = self.f.read(size)
        self.n += len(b)
        return b


def _untar(ctx, archive, into, wanted, meter):
    """Only the wanted files of a .tar.xz, in one pass. A wanted file that is a link to another one
    becomes a copy of it, with a second pass when that one was not wanted itself."""
    links, targets = {}, set()

    def one_pass(select):
        total = os.path.getsize(archive)
        with open(archive, "rb") as raw:
            counted = _Counted(raw)
            with tarfile.open(fileobj=counted, mode="r|xz") as t:
                for m in t:
                    ctx.progress(meter.SHARE + (0.99 - meter.SHARE) * counted.n / total,
                                 f"Unpacking LLVM: {100 * counted.n // total}%")
                    name = m.name.split("/", 1)[-1]
                    if not select(name) or ".." in name.split("/"):
                        continue
                    if m.issym() or m.islnk():
                        base = os.path.dirname(name) if m.issym() else ""
                        target = os.path.normpath(os.path.join(base, m.linkname)).replace("\\", "/")
                        links[name] = target if m.issym() else m.linkname.split("/", 1)[-1]
                    elif m.isfile():
                        out = os.path.join(into, *name.split("/"))
                        os.makedirs(os.path.dirname(out), exist_ok=True)
                        with t.extractfile(m) as src, open(out, "wb") as dst:
                            shutil.copyfileobj(src, dst, 1 << 20)

    at = lambda name: os.path.join(into, *name.split("/"))
    one_pass(wanted)
    targets = {t for t in links.values() if not os.path.isfile(at(t)) and t not in links}
    if targets:
        one_pass(lambda name: name in targets)
    for name, target in links.items():
        while target in links:
            target = links[target]
        os.makedirs(os.path.dirname(at(name)), exist_ok=True)
        shutil.copy2(at(target), at(name))


def _archive_tool(ctx, item, folder, meter, unpack, must):
    """Download item, unpack it to tools/folder by way of folder.new, delete the download."""
    dest = os.path.join(ctx.tools, folder)
    if ctx.done("tool-" + folder, item["sha"]):
        return
    archive = download(ctx, item, os.path.join(ctx.tools, "dl"), meter)
    meter.show(f"Unpacking {item['name']}. This can take a few minutes.")
    new = dest + ".new"
    _remove(new)
    try:
        unpack(archive, new)
    except (tarfile.TarError, zipfile.BadZipFile, EOFError) as e:
        raise SetupError(f"{item['name']} could not be unpacked. Start setup again.", detail=str(e))
    missing = [m for m in must if not os.path.isfile(os.path.join(new, *m.split("/")))]
    if missing:
        raise SetupError(f"{item['name']} is missing files after unpacking. Start setup again.", detail=str(missing))
    _remove(dest)
    retry_os(os.replace, new, dest)
    _remove(archive)
    ctx.mark("tool-" + folder, item["sha"], [os.path.join(dest, *m.split("/")) for m in must])


# ---------------------------------------------------------------- MSVC and the Windows SDK

def _plan(manifest):
    """Out of Microsoft's list: the C++ packages' files, and the SDK's files by name."""
    with open(manifest, encoding="utf-8-sig") as f:
        packages = {}
        for p in json.load(f)["packages"]:
            packages.setdefault(p["id"].lower(), []).append(p)

    def item(payload):
        name = payload["fileName"].replace("\\", "/").split("/")[-1]
        return dict(name="Microsoft C++ files", file=name, size=payload["size"], sha=payload["sha256"].lower(),
                    url=payload["url"])

    vsix = [item(pl) for part in MSVC_PARTS for pl in packages[f"microsoft.vc.{MSVC}.{part}"][0]["payloads"]]
    component = packages[f"microsoft.visualstudio.component.windows11sdk.{SDK}"][0]
    sdk = packages[next(iter(component["dependencies"])).lower()][0]
    files = {pl["fileName"].replace("\\", "/").split("/")[-1].lower(): item(pl) for pl in sdk["payloads"]}
    msis = [files[f"{name}-x86_en-us.msi".lower()] for name in SDK_MSIS]
    return vsix, msis, files


def _cab_names(msi):
    """The .cab files an .msi says it needs (their names are 32 hex digits)."""
    with open(msi, "rb") as f:
        data = f.read()
    i = data.find(b".cab")
    while i >= 0:
        yield data[max(i - 32, 0):i + 4].decode("ascii", "replace").lower()
        i = data.find(b".cab", i + 4)


def _msiexec(ctx, msi, target):
    """Unpack an .msi ("administrative install": nothing is installed, no admin)."""
    # msiexec wants the quotes around the value only, so this is one string, not an argument list
    command = f'msiexec.exe /a "{msi}" /qn TARGETDIR="{target}"'
    for _ in range(20):
        ctx.check()
        code = subprocess.run(command, stdin=subprocess.DEVNULL, timeout=900,
                              creationflags=BELOW_NORMAL | NO_WINDOW).returncode
        if code != 1618:        # another installation is running
            break
        ctx.say("Waiting for another installation on this PC to finish.")
        time.sleep(15)
    if code:
        raise SetupError("Windows could not unpack Microsoft's files. Restart the PC and start setup again.",
                         detail=f"msiexec code {code} for {os.path.basename(msi)}")


def _odd_path(path):
    """msiexec fails on letters outside the PC's own code page, reads [x] in a path as a property, and
    will not go through a link a user made."""
    try:
        path.encode("mbcs", "strict")
    except UnicodeError:
        return True
    return any(c in path for c in "[]{}") or \
        os.path.normcase(os.path.realpath(path)) != os.path.normcase(os.path.abspath(path))


def _microsoft(ctx, meter):
    sysroot, redist = os.path.join(ctx.tools, "winsysroot"), os.path.join(ctx.tools, "redist")
    key = [MANIFEST["sha"], MSVC, SDK]
    if ctx.done("tool-msvc", key):
        return
    dl = os.path.join(ctx.tools, "dl")
    manifest = download(ctx, MANIFEST, dl, meter)
    vsix, msis, files = _plan(manifest)
    ms = os.path.join(dl, "ms")
    meter.total += sum(i["size"] for i in vsix + msis) - MS_ESTIMATE
    have = [download(ctx, i, ms, meter) for i in vsix]
    msi_paths = [download(ctx, i, ms, meter) for i in msis]
    cabs = sorted({c for m in msi_paths for c in _cab_names(m)} & set(files))
    meter.total += sum(files[c]["size"] for c in cabs)
    for c in cabs:
        download(ctx, files[c], ms, meter)

    new = sysroot + ".new"
    _remove(new)
    meter.show("Unpacking Microsoft's C++ files.")
    for path in have:
        _unzip(path, new, keep=lambda n: n.startswith("Contents/"))
    if os.path.isdir(os.path.join(new, "Contents")):
        for name in os.listdir(os.path.join(new, "Contents")):
            retry_os(os.replace, os.path.join(new, "Contents", name), os.path.join(new, name))
        os.rmdir(os.path.join(new, "Contents"))

    # an odd folder name: unpack in the Windows temporary folder and move the result here
    odd = _odd_path(ctx.tools)
    stage = os.path.join(os.environ["TEMP"], f"setup-msi-{os.getpid()}") if odd else os.path.join(ms, "out")
    _remove(stage)
    os.makedirs(stage)
    try:
        if odd:
            for m in msi_paths:
                shutil.copy2(m, stage)
            for c in cabs:
                shutil.copy2(os.path.join(ms, files[c]["file"]), stage)
            msi_paths = [os.path.join(stage, os.path.basename(m)) for m in msi_paths]
        out = os.path.join(stage, "unpack")
        for i, m in enumerate(msi_paths, 1):
            meter.show(f"Unpacking the Windows SDK ({i} of {len(msi_paths)}).")
            _msiexec(ctx, m, out)
        kits = os.path.join(out, "Windows Kits")
        if not os.path.isdir(kits):
            raise SetupError("The Windows SDK did not unpack. Start setup again.", detail=out)
        shutil.move(kits, os.path.join(new, "Windows Kits"))
    finally:
        shutil.rmtree(stage, ignore_errors=True)

    # the runtime DLLs, in a folder of their own
    new_redist = redist + ".new"
    _remove(new_redist)
    os.makedirs(new_redist)
    for folder, _, names in os.walk(os.path.join(new, "VC", "Redist")):
        for n in names:
            if n.lower() in REDIST_DLLS and "onecore" not in folder.lower() and "debug" not in folder.lower():
                shutil.copy2(os.path.join(folder, n), os.path.join(new_redist, n.lower()))
    shutil.rmtree(os.path.join(new, "VC", "Redist"), ignore_errors=True)

    must = _sysroot_files(new)
    missing = [p for p in must if not os.path.isfile(p)] + \
              [n for n in REDIST_DLLS if not os.path.isfile(os.path.join(new_redist, n))]
    if missing:
        raise SetupError("Microsoft's files are incomplete after unpacking. Start setup again.", detail=str(missing))
    for done, final in ((new, sysroot), (new_redist, redist)):
        _remove(final)
        retry_os(os.replace, done, final)
    _remove(ms)
    _remove(manifest)
    ctx.mark("tool-msvc", key, _sysroot_files(sysroot) + [os.path.join(redist, n) for n in REDIST_DLLS])


def _sysroot_files(sysroot):
    """A few files that show the headers and libraries are all there."""
    def only(*parts):
        base = os.path.join(sysroot, *parts)
        return os.path.join(base, sorted(os.listdir(base))[-1]) if os.path.isdir(base) else base

    vc, include, lib = only("VC", "Tools", "MSVC"), only("Windows Kits", "10", "Include"), \
        only("Windows Kits", "10", "Lib")
    return [os.path.join(vc, "include", "vector"), os.path.join(vc, "lib", "x64", "msvcrt.lib"),
            os.path.join(vc, "lib", "x64", "msvcprt.lib"), os.path.join(include, "um", "d3d12.h"),
            os.path.join(include, "ucrt", "stdio.h"), os.path.join(include, "shared", "dxgi1_6.h"),
            os.path.join(lib, "um", "x64", "d3d12.lib"), os.path.join(lib, "um", "x64", "kernel32.lib"),
            os.path.join(lib, "ucrt", "x64", "ucrt.lib")]


# ---------------------------------------------------------------- what other steps call

def run(ctx, accept_licence=False):
    ctx.step = "tools"
    microsoft = not ctx.done("tool-msvc", [MANIFEST["sha"], MSVC, SDK])
    if microsoft and not accept_licence:
        raise SetupError("The C++ build tools are Microsoft's. Tick the box that accepts Microsoft's licence "
                         f"for them ({LICENCE_URL}), then start setup again.")
    todo = [i for i, folder in ((CMAKE, "cmake"), (NINJA, "ninja"), (LLVM, "llvm"))
            if not ctx.done("tool-" + folder, i["sha"])]
    if not todo and not microsoft:
        return ctx.progress(1)
    ctx.need_space(6, "Getting the build tools")
    meter = Meter(ctx, sum(i["size"] for i in todo) + (MANIFEST["size"] + MS_ESTIMATE if microsoft else 0))
    ctx.say("Downloading the build tools.")

    def cmake(a, new):
        _unzip(a, new, strip=1, keep=lambda n: n.startswith(("bin/", "share/")))

    _archive_tool(ctx, CMAKE, "cmake", meter, cmake, ["bin/cmake.exe"])
    _archive_tool(ctx, NINJA, "ninja", meter, _unzip, ["ninja.exe"])
    _microsoft(ctx, meter)
    _archive_tool(ctx, LLVM, "llvm", meter, lambda a, new: _untar(ctx, a, new, _llvm_wanted, meter),
                  [f"bin/{x}.exe" for x in LLVM_EXES])
    ctx.progress(1, "The build tools are ready.")


def rpcs3(ctx):
    """The checked RPCS3 .7z; its path."""
    return download(ctx, RPCS3, os.path.join(ctx.tools, "dl"))


def show(event):
    if event["type"] == "message":
        print(event["text"], flush=True)
    elif time.monotonic() - show.last >= 5 or event["fraction"] >= 1:
        show.last = time.monotonic()
        print(f"  {100 * event['fraction']:.0f}% {event['text']}", flush=True)


show.last = 0.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--accept-build-tools-licence", action="store_true")
    a = ap.parse_args()
    ctx = Ctx(a.root, emit=show)
    try:
        run(ctx, a.accept_build_tools_licence)
        print(rpcs3(ctx))
    except SetupError as e:
        ctx.log(f"{e.message} {e.detail}")
        print(e.message)
        return e.code
    except (Cancelled, KeyboardInterrupt):
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
