"""Make the download: Sly4Recomp-<version>-Windows-x64.zip, source only.

    python setup\\package.py [--out work\\setup\\out] [--version X] [--working-tree] [--incomplete]

Takes port, ps3recomp and setup files from git at HEAD (--working-tree: setup and the documents from
disk) plus third_party\\sdl3, then examines every file. It stops with a list and writes nothing if a
file is Sony's or the game's, generated from the game, holds what could be a key, holds personal
data, or is not on the allow list. Findings are printed without the value that caused them.
"""
import argparse
import fnmatch
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import zipfile
from collections import namedtuple

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOP = "Sly4Recomp"
STAMP = (2026, 1, 1, 0, 0, 0)          # every entry gets this time, so the same sources give the same zip

Entry = namedtuple("Entry", "name data source")
Finding = namedtuple("Finding", "kind path line what")

NOTICES = ("LICENSE.txt", "LICENSE-TotK-Recomp.txt", "LICENSE-SavageWindRecomp.txt")

# (f) The allow list, on names inside the zip. * matches across folders.
ALLOW = [
    "Setup.cmd", "README.md", "CREDITS.md", "LICENSE", "docs/SETUP.md", "recomplauncher.json",
    "setup/*.py", "setup/*.json", "setup/*.cmd", "setup/*.ps1",
    "port/*",
    "ps3recomp/CMakeLists.txt", "ps3recomp/LICENSE", "ps3recomp/CONTRIBUTORS.md",
    "ps3recomp/cmake/PS3RecompSPU.cmake",
    "ps3recomp/include/*", "ps3recomp/libs/*", "ps3recomp/runtime/*",
    "ps3recomp/tools/*.py", "ps3recomp/tools/*.json",
    "ps3recomp/third_party/at3_stub/*", "ps3recomp/third_party/fidelityfx/*",
    "ps3recomp/third_party/fsr1/*",
    *("ps3recomp/third_party/smaa/" + n for n in ("AreaTex.h", "SearchTex.h", "SMAA.hlsl", "smaa_hlsl.h", "gen_smaa_hlsl.py", "LICENSE.txt")),
    "ps3recomp/third_party/xess/*",
    # the notices of what libs/video/rsx_vulkan_fsr3.cpp and its neighbour are adapted from; the rest of the folder stays out
    *("ps3recomp/third_party/fidelityfx_vk/" + n for n in NOTICES),
    "third_party/sdl3/LICENSE.txt", "third_party/sdl3/cmake/*.cmake",
    "third_party/sdl3/include/SDL3/*.h", "third_party/sdl3/lib/*.lib",
]
# Left out without complaint: tests, tools for other games or for work on the port, and the
# game-derived shader.
LEAVE_OUT = [
    "port/shaders/*", "setup/tests/*", "*/__pycache__/*", "*.pyc",
    "port/recomplauncher.next.json",                       # the launcher file for this folder; the zip has its own
    "port/tools/run.py", "port/tools/watch_play.py",       # developer test runners with this PC's paths
    "ps3recomp/tools/extract_jobmods.py",                  # for other games, and holds Sony's keys
    "ps3recomp/tools/pkg_extract.py", "port/tools/unpack_pkg.py",      # holds Sony's keys; setup uses RPCS3
    "ps3recomp/*/tests/*", "ps3recomp/tools/test_*.py", "ps3recomp/tools/*/*",
]
REQUIRED = ["Setup.cmd", "README.md", "CREDITS.md", "LICENSE", "docs/SETUP.md", "recomplauncher.json",
            "setup/bootstrap.ps1", "setup/setup_window.py", "setup/common.py",
            "setup/engine.py", "setup/checks.py", "setup/fetch_tools.py", "setup/game_files.py", "setup/sevenzip.py", "setup/translate.py",
            "setup/build.py", "setup/prepare.cmd", "port/CMakeLists.txt", "port/hooks.txt", "ps3recomp/CMakeLists.txt",
            "third_party/sdl3/lib/SDL3-static.lib",
            *("ps3recomp/third_party/fidelityfx_vk/" + n for n in NOTICES)]

# The only binary files that may ship: SDL 3.5.0 built as a static library (zlib licence).
# A rebuilt SDL has another hash: check where it came from, then change it here.
BINARIES = {
    "third_party/sdl3/lib/SDL3-static.lib": "3d80a53e8d8d031fd370948996ad7fa1289ca86f9cba2d67ab8d3c14e5ad5f30",
    "third_party/sdl3/lib/SDL3_test.lib": "8fab6e30f670c54a0f928ff551c738d93c8320c173417ff8f0beaf242c712970",
}

# (d) Files whose long constants a person has looked at. The digest covers exactly the flagged
# values, so any new or changed one stops the build again. It is cut to 16 characters so that
# this table does not flag itself.
REVIEWED = {
    "ps3recomp/libs/filesystem/edat.c": ("e4687135fceca866", "the standard AES tables and their test values; its keys are blanked"),
    "ps3recomp/runtime/ppu/sdata_decrypt.h": ("b28cb12f5002522f", "the standard AES tables; its keys are blanked"),
    "port/tests/spurs_test.cpp": ("4a9384434e8f128f", "SPU instructions of a test"),
    "setup/fetch_tools.py": ("853d1ac3f9be23a8", "SHA-256 of the downloads, and addresses that hold hashes"),
    "setup/package.py": ("c48df2620b8b16a8", "SHA-256 of the SDL libraries"),
    "setup/translate.py": ("2df446aaba8a26a1", "SHA-256 of the input files"),
    "setup/game_files.py": ("c2bb94ce1b0decfb", "SHA-256 of the input files"),
    "setup/bootstrap.ps1": ("0b7fac96dd7107b6", "SHA-256 of the Python download"),
    "ps3recomp/include/ps3emu/nid.h": ("c21e5c49a57fa9f6", "the fixed suffix for hashing function names; decrypts nothing"),
    "ps3recomp/tools/nid_database.py": ("b2a19f22bcb30f5c", "the fixed suffix for hashing function names; decrypts nothing"),
    "ps3recomp/libs/codec/cellAtrac.c": ("1ac92252bbfbf620", "a file format's GUID"),
    "ps3recomp/libs/codec/stb_image_write.h": ("1ebd45ecc5d528af", "JPEG tables"),
    "ps3recomp/libs/video/rsx_tiling.h": ("5a164aa712c507e1", "a git commit id in a link"),
    "ps3recomp/runtime/spu/spu_helpers.h": ("b1e79e8b2a8d8b36", "SIMD lane numbers"),
    "ps3recomp/tools/ppu_lifter.py": ("0582fd2bc6e0ce04", "shuffle index tables"),
    "ps3recomp/third_party/fidelityfx/source.json": ("57980823d30d8498", "git commit and SHA-256 of copied files"),
    "ps3recomp/third_party/fsr1/source.json": ("50d02ca119e5608f", "git commit and SHA-256 of copied files"),
    "ps3recomp/third_party/xess/source.json": ("cb6ac42a6b82c16d", "SHA-256 of copied files"),
    "ps3recomp/third_party/smaa/AreaTex.h": ("7e3b27382ee7e74b", "the edge smoothing texture; the file is SMAA's own, by its SHA-256"),
    "ps3recomp/third_party/fsr1/ffx_a.h": ("3086fb925984a8bd", "number conversion tables"),
    "third_party/sdl3/include/SDL3/SDL_egl.h": ("9b8126f80496bf1d", "a git commit id"),
    "third_party/sdl3/include/SDL3/SDL_opengles2_khrplatform.h": ("9b8126f80496bf1d", "a git commit id"),
    "third_party/sdl3/include/SDL3/SDL_opengl_glext.h": ("9b8126f80496bf1d", "a git commit id"),
    "third_party/sdl3/include/SDL3/SDL_gamepad.h": ("1cf6194f0f96e574", "a controller id in an example"),
    "third_party/sdl3/include/SDL3/SDL_gpu.h": ("beddafda77414706", "a driver version in a comment"),
    "third_party/sdl3/include/SDL3/SDL_stdinc.h": ("dbae102bb585197d", "the digits of pi"),
}

# Sony's keys for encrypted data files, compiled into the runtime. The port never needs them: setup
# has RPCS3 decrypt the one encrypted file, and the runtime opens files that are not encrypted as
# they are. So the zip gets zeros in their place. A key that is not found stops the build.
BLANKED = {
    "ps3recomp/libs/filesystem/edat.c": ["EDAT_KEY_0", "EDAT_KEY_1", "KLIC_CANDIDATES", "NP_OMAC_KEY_2",
                                         "SDAT_KEY"],
    "ps3recomp/runtime/ppu/sdata_decrypt.h": ["SDAT_KEY", "EDAT_KEY_0"],
}

SONY_EXT = {".pkg", ".rap", ".rif", ".edat", ".psarc", ".self", ".sprx", ".prx", ".elf", ".pup",
            ".sdat", ".sfo", ".bik", ".bk2", ".pamf", ".trp", ".rco", ".p3t", ".gxt"}
SONY_MAGIC = [(b"SCE\0", "a signed PS3 program or firmware part"), (b"\x7fELF", "an ELF program"),
              (b"\x7fPKG", "a PSN package"), (b"SCEUF", "PS3 firmware"), (b"NPD\0", "an encrypted PS3 data file"),
              (b"PSAR", "a game archive"), (b"\0PSF", "a PARAM.SFO"), (b"PAMF", "a PS3 video")]

GENERATED_NAME = re.compile(r"(^|/)(ppu_recomp|spu_recomp|libsre_recomp|libsre_exports|libsre_image|"
                            r"taskset_policy_bytes|ppu_hle_nids)[^/]*$|(^|/)(spu_workloads\.c|functions\.json)$|"
                            r"_spu_register\.c$")
GENERATED_HEAD = re.compile(r"Auto-generated by (ppu_lifter|spu_lifter|spu_regions|gen_hle_nids)|"
                            r"[Gg]enerated by (gen_libsre_exports|port/tools/lift_spu|tools/lift_jobmods|"
                            r"tools/build_spu_workloads|tools/gen_spu_workloads)")
LIFTED_FUNC = re.compile(r"^(?:extern \"C\" )?void (?:libsre_)?func_[0-9A-F]{8}\(ppu_context", re.M)
SHADER_NAME = re.compile(r"(^|/)[0-9a-f]{16}\.(hlsl|glsl|spv|cso|dxbc|fp|vp)$")

_SEP = r"(?:\s|,|/\*.*?\*/|//[^\n]*\n)*"
KEY_PATTERNS = [
    ("hex string", re.compile(r"(?<![0-9A-Za-z_])(?:0[xX])?([0-9A-Fa-f]{32,})(?![0-9A-Za-z_])"), 32),
    ("spaced hex bytes", re.compile(r"(?<![0-9A-Za-z_])(?:[0-9A-Fa-f]{2}[ :]){15,}[0-9A-Fa-f]{2}(?![0-9A-Za-z_])"), 16),
    ("escaped bytes", re.compile(r"(?:\\x[0-9A-Fa-f]{2}){16,}"), 16),
    ("byte array", re.compile(r"(?:\b0[xX][0-9A-Fa-f]{1,2}[uU]?\s*,%s){15,}0[xX][0-9A-Fa-f]{1,2}\b" % _SEP), 16),
    ("32-bit word array", re.compile(r"(?:\b0[xX][0-9A-Fa-f]{8}[uUlL]*\s*,%s){3,}0[xX][0-9A-Fa-f]{8}\b" % _SEP), 4),
    ("64-bit words", re.compile(r"\b0[xX][0-9A-Fa-f]{16}[uUlL]*\s*,%s0[xX][0-9A-Fa-f]{16}\b" % _SEP), 2),
]

USER_PATH = re.compile(r"(?:\b[A-Za-z]:|(?<![\w.])/[a-z])[\\/]+Users[\\/]+(?!Public\b|Default\b|name\b|you\b)[^\\/<>%{}$*\s\"']+",
                       re.I)
E_DRIVE = re.compile(r"(?<![A-Za-z0-9_%])E:(?:\\\\|\\(?![ntr0\"'])|/(?!/))[A-Za-z0-9_]")
EMAIL = re.compile(r"(?<![\w.+-])[\w.+-]+@(?![\w.-]*(?:example|noreply))[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}(?![\w-])")
ATTRIBUTION = ("third_party/", "ps3recomp/third_party/", "ps3recomp/CONTRIBUTORS.md")


class Refused(Exception):
    def __init__(self, findings):
        super().__init__(f"{len(findings)} findings")
        self.findings = findings


def matches(name, patterns):
    return any(fnmatch.fnmatchcase(name, p) for p in patterns)


def is_binary(data):
    return b"\0" in data


def _key_like(kind, text):
    """Leaves out runs that plainly are not keys: fill values and bit masks."""
    values = re.findall(r"0[xX]([0-9A-Fa-f]+)", text)
    if kind in ("hex string", "spaced hex bytes"):
        return len(set(re.sub(r"[^0-9A-Fa-f]", "", text).lower().removeprefix("0x"))) >= 6
    if kind == "escaped bytes":
        return len(set(re.findall(r"x(..)", text))) >= 6
    if kind == "byte array":
        return len(set(v.lower() for v in values)) >= 8
    return all(len(set(v.lower())) >= 4 for v in values) and len(set(values)) >= min(len(values), 4)


def key_findings(name, text):
    """[(line, kind, length, matched text)] of constants that could be keys."""
    found = []
    for kind, pattern, least in KEY_PATTERNS:
        for m in pattern.finditer(text):
            s = m.group(0)
            if kind.endswith("array") or kind == "64-bit words":
                s = re.sub(r"/\*.*?\*/|//[^\n]*", " ", s, flags=re.S)
                length = len(re.findall(r"0[xX][0-9A-Fa-f]+", s))
            elif kind == "hex string":
                length = len(m.group(1))
            else:
                length = len(re.findall(r"[0-9A-Fa-f]{2}(?![0-9A-Fa-f])", s))
            if length >= least and _key_like(kind, s):
                found.append((text.count("\n", 0, m.start()) + 1, kind, length, re.sub(r"\s", "", s).lower()))
    return found


def digest(found):
    return hashlib.sha256("|".join(sorted(f[3] for f in found)).encode()).hexdigest()[:16]


def shader_lines(folder):
    """Lines long enough to be recognisable, from the shaders that may not ship."""
    lines = set()
    for base, _, files in os.walk(folder):
        for f in files:
            with open(os.path.join(base, f), encoding="utf-8", errors="replace") as h:
                lines.update(s for s in (x.strip() for x in h) if len(s) >= 24)
    return lines


def check(entries, words=(), shaders=(), reviewed=None):
    """All findings for the files about to go into the zip. words: names that must not appear."""
    reviewed = REVIEWED if reviewed is None else reviewed
    word = re.compile(r"(?<![A-Za-z0-9])(?:%s)(?![A-Za-z0-9])" % "|".join(map(re.escape, words)), re.I) if words else None
    shaders, out = set(shaders), []
    for name, data, _ in entries:
        add = lambda kind, line, what: out.append(Finding(kind, name, line, what))
        ext = os.path.splitext(name)[1].lower()
        if ext in SONY_EXT:
            add("sony", 0, f"a {ext} file")
        for magic, what in SONY_MAGIC:
            # the text check keeps a source file that merely starts with these letters
            if data.startswith(magic) and (is_binary(data[:64]) or magic in (b"SCEUF",)):
                add("sony", 0, f"looks like {what}")
        if re.match(rb"BIK[bfghik]", data) or data.startswith(b"KB2"):
            if is_binary(data[:64]):
                add("sony", 0, "looks like a Bink video")
        if GENERATED_NAME.search(name):
            add("generated", 0, "the name of a file made from the game or firmware")
        if SHADER_NAME.search(name) or name.startswith("port/shaders/"):
            add("shader", 0, "a game shader, or one made from it")
        if not matches(name, ALLOW) or matches(name, LEAVE_OUT):
            add("not allowed", 0, "not on the allow list")

        if is_binary(data):
            if BINARIES.get(name) != hashlib.sha256(data).hexdigest():
                add("binary", 0, "a binary file that is not expected")
            text = data.decode("latin-1")
            for m in ([USER_PATH.search(text), word.search(text) if word else None]):
                if m:
                    add("personal", 0, "a user's folder or name inside the binary")
            continue
        text = data.decode("utf-8", "replace")

        if ext in (".c", ".cpp", ".h", ".inc", ".hpp", ".hlsl"):
            if GENERATED_HEAD.search("\n".join(text.split("\n", 6)[:6])):
                add("generated", 1, "the header of a generated file")
            if len(LIFTED_FUNC.findall(text)) >= 5:
                add("generated", 0, "translated guest functions")
        if shaders:
            run = 0
            for n, line in enumerate(text.split("\n"), 1):
                run = run + 1 if line.strip() in shaders else 0
                if run == 4:
                    add("shader", n - 3, "text of a game shader")

        keys = key_findings(name, text)
        if keys and reviewed.get(name, ("",))[0] != digest(keys):
            for line, kind, length, _v in sorted(keys):
                add("key?", line, f"{kind}, length {length}")

        attributed = name.startswith(ATTRIBUTION)
        for n, line in enumerate(text.split("\n"), 1):
            if not name.startswith("third_party/") and USER_PATH.search(line):
                add("personal", n, "a path in a user's folder")
            if E_DRIVE.search(line):
                add("personal", n, "a path on drive E:")
            if not attributed and not re.search(r"Copyright|\(C\)|SPDX", line) and EMAIL.search(line):
                add("personal", n, "an e-mail address")
            if word and word.search(line):
                add("personal", n, "a name from this PC")
    return out


def blank_keys(entry):
    """The entry with zeros in the arrays BLANKED names, everything else unchanged."""
    text = entry.data.decode("utf-8")
    for name in BLANKED.get(entry.name, ()):
        # from the name to the end of its initialiser: "};"
        text, n = re.subn(r"\b%s\s*(?:\[\w*\]\s*)+=\s*\{.*?\}\s*;" % name,
                          lambda m: re.sub(r"\b0[xX][0-9A-Fa-f]{2}\b", "0x00", m.group(0)), text, flags=re.S)
        if n != 1:
            raise Refused([Finding("key?", entry.name, 0, f"{name} was not found once, so it is not blanked")])
    return entry._replace(data=text.encode("utf-8"), source=entry.source + ", keys blanked")


def git(repo, *args, stdin=None):
    return subprocess.run(["git", "-C", repo, "-c", "core.quotepath=off", *args], input=stdin, check=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE).stdout


def git_files(repo, prefix, wanted):
    """Entries for the files at HEAD of `repo` that `wanted(name in the zip)` accepts."""
    commit = git(repo, "rev-parse", "--short=12", "HEAD").decode().strip()
    listed = []
    for item in git(repo, "ls-tree", "-r", "-z", "HEAD").split(b"\0"):
        if item:
            meta, path = item.split(b"\t", 1)
            mode, kind, blob = meta.split()
            name = prefix + path.decode("utf-8")
            if kind == b"blob" and mode != b"120000" and wanted(name):
                listed.append((name, blob))
    out = io.BytesIO(git(repo, "cat-file", "--batch", stdin=b"".join(b + b"\n" for _, b in listed)))
    entries = []
    for name, _ in listed:
        size = int(out.readline().split()[2])
        entries.append(Entry(name, out.read(size), f"{prefix.rstrip('/') or 'port repository'}@{commit}"))
        out.read(1)
    return entries


def disk_files(root, rel, source):
    """Entries for a file, or for every file below a folder, as they are on disk."""
    top = os.path.join(root, rel)
    paths = [top] if os.path.isfile(top) else [os.path.join(b, f) for b, _, fs in os.walk(top) for f in fs]
    entries = []
    for p in paths:
        name = os.path.relpath(p, root).replace("\\", "/")
        if not matches(name, LEAVE_OUT):
            with open(p, "rb") as f:
                entries.append(Entry(name, f.read(), source))
    return entries


RELEASE_LAUNCHER = "setup/recomplauncher.release.json"
DOCS = ["Setup.cmd", "README.md", "CREDITS.md", "LICENSE", "docs/SETUP.md"]


def collect(root, working_tree=False):
    def ours(name):
        return (name.startswith(("port/", "setup/")) or name in DOCS) and not matches(name, LEAVE_OUT)

    if working_tree:
        entries = git_files(root, "", lambda n: n.startswith("port/") and not matches(n, LEAVE_OUT))
        for rel in ["setup", *DOCS]:
            entries += disk_files(root, rel, "working tree")
    else:
        entries = git_files(root, "", ours)
    entries += git_files(os.path.join(root, "ps3recomp"), "ps3recomp/",
                         lambda n: matches(n, ALLOW) and not matches(n, LEAVE_OUT))
    entries += disk_files(root, "third_party/sdl3", "third_party folder (not in git)")
    # A downloaded copy gets the release launcher file under the name RecompLauncher looks for.
    entries += [Entry("recomplauncher.json", e.data, e.source) for e in entries if e.name == RELEASE_LAUNCHER]
    entries = [blank_keys(e) if e.name in BLANKED else e for e in entries]
    # cmd.exe misreads labels in files with LF line ends
    return [e._replace(data=e.data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
            if e.name.lower().endswith((".cmd", ".bat")) else e for e in entries]


def private_words(root):
    """User and computer name, git's author, and any lines of work/setup/private_words.txt."""
    words = [os.environ.get("USERNAME", ""), os.environ.get("COMPUTERNAME", "")]
    for key in ("user.name", "user.email"):
        try:
            words.append(git(root, "config", key).decode().strip())
        except (OSError, subprocess.CalledProcessError):
            pass
    try:
        with open(os.path.join(root, "work", "setup", "private_words.txt"), encoding="utf-8-sig") as f:
            words += f.read().split("\n")
    except OSError:
        pass
    return sorted({w.strip() for w in words if len(w.strip()) >= 4})


def version_of(entries):
    for e in entries:
        if e.name == "port/CMakeLists.txt":
            m = re.search(rb"project\([^)]*?\bVERSION\s+([0-9][0-9.]*)", e.data, re.S)
            if m:
                return m.group(1).decode()
    return "0.0.0"


def write_zip(entries, path, version):
    entries = sorted(entries, key=lambda e: e.name)
    manifest = {"version": version, "files": [
        {"path": e.name, "from": e.source, "size": len(e.data), "sha256": hashlib.sha256(e.data).hexdigest()}
        for e in entries]}
    entries.append(Entry("MANIFEST.json", json.dumps(manifest, indent=1).encode(), ""))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with zipfile.ZipFile(path + ".tmp", "w") as z:
        for e in entries:
            info = zipfile.ZipInfo(f"{TOP}/{e.name}", STAMP)
            info.compress_type, info.create_system, info.external_attr = zipfile.ZIP_DEFLATED, 0, 0
            z.writestr(info, e.data, compresslevel=9)
    os.replace(path + ".tmp", path)


def build(root, out_dir, version=None, working_tree=False, incomplete=False, words=None, reviewed=None):
    """Collect, check, write. Returns (path, entries); raises Refused and writes nothing."""
    entries = collect(root, working_tree)
    findings = check(entries, private_words(root) if words is None else words,
                     shader_lines(os.path.join(root, "port", "shaders")), reviewed)
    names = [e.name for e in entries]
    findings += [Finding("twice", n, 0, "two files with this name")
                 for n in sorted({n for n in names if names.count(n) > 1})]
    if not incomplete:
        findings += [Finding("missing", n, 0, "needed, and not there" + ("" if working_tree else " at HEAD"))
                     for n in REQUIRED if n not in names]
    if findings:
        raise Refused(findings)
    version = version or version_of(entries)
    path = os.path.join(out_dir, f"Sly4Recomp-{version}-Windows-x64.zip")
    write_zip(entries, path, version)
    return path, entries


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    p.add_argument("--out", default=os.path.join(ROOT, "work", "setup", "out"))
    p.add_argument("--version")
    p.add_argument("--working-tree", action="store_true", help="take setup and the documents from disk")
    p.add_argument("--incomplete", action="store_true", help="for testing: do not ask for every needed file")
    a = p.parse_args(argv)
    try:
        path, entries = build(ROOT, os.path.abspath(a.out), a.version, a.working_tree, a.incomplete)
    except Refused as r:
        print(f"No zip was made. {len(r.findings)} findings:")
        for f in sorted(r.findings, key=lambda f: (f.kind, f.path, f.line)):
            print(f"  [{f.kind}] {f.path}" + (f":{f.line}" if f.line else "") + f"  {f.what}")
        return 1
    for name in sorted({e.name for e in entries} & set(REVIEWED)):
        print(f"Reviewed constants in {name}: {REVIEWED[name][1]}")
    print(f"{path}: {len(entries)} files, {sum(len(e.data) for e in entries) / 1e6:.1f} MB, "
          f"{os.path.getsize(path) / 1e6:.1f} MB as a zip")
    return 0


if __name__ == "__main__":
    sys.exit(main())
