"""Instant checks of the PC and of the three files the player picked.

Each returns a short line for the window, or raises SetupError with what to do.
"""
import ctypes
import os
import platform
import shutil
import struct
import sys

from common import BAD_FILES, BAD_PC, SetupError, memory_gb

CONTENT_ID = "UP9000-NPUA80875_00-SLYCOOPERPSN0000"
PKG_SIZE = 16_839_326_864
TESTED_FIRMWARE = (4, 93)
SPACE_GB = 35              # a whole new install
BUILD_GB = 8               # what the later steps still need once the game files are there
MAX_PATH_LEN = 80          # build folders add well over 150 characters; Windows allows 260
MIN_MEMORY_GB = 14         # a 16 GB PC, less what its graphics may take


def _bad(text):
    return SetupError(text, BAD_FILES)


# the PC ---------------------------------------------------------------------
def _inside(path, parent):
    path, parent = os.path.normcase(path), os.path.normcase(parent).rstrip("\\")
    return path == parent or path.startswith(parent + "\\")


def _folder_size(path):
    total = 0
    for folder, _, files in os.walk(path):
        for name in files:
            try:
                total += os.path.getsize(os.path.join(folder, name))
            except OSError:
                pass
    return total


def _file_system(path):
    name = ctypes.create_unicode_buffer(64)
    ctypes.windll.kernel32.GetVolumeInformationW(os.path.splitdrive(path)[0] + "\\", None, 0, None, None,
                                                 None, name, len(name))
    return name.value


def check_folder(root):
    """The install folder alone, so the window can check it before anything is created."""
    parts = root.lower().split("\\")
    synced = [os.environ.get(v) for v in ("OneDrive", "OneDriveConsumer", "OneDriveCommercial")]
    if any(p == "onedrive" or p.startswith("onedrive - ") for p in parts) or \
            any(s and _inside(root, s) for s in synced):
        raise SetupError("This folder is in OneDrive, which would upload the game and can lock its files. "
                         "Move the setup folder somewhere else, for example C:\\Games\\Sly4.", BAD_PC)
    system = [os.environ.get(v) for v in ("ProgramFiles", "ProgramFiles(x86)", "ProgramW6432")]
    if any(p.startswith("program files") for p in parts) or any(s and _inside(root, s) for s in system):
        raise SetupError("Windows does not let programs write in Program Files. "
                         "Move the setup folder somewhere else, for example C:\\Games\\Sly4.", BAD_PC)
    if len(root) > MAX_PATH_LEN:
        raise SetupError(f"The folder's path is too long ({len(root)} characters, at most {MAX_PATH_LEN}). "
                         "Move the setup folder closer to the drive, for example C:\\Games\\Sly4.", BAD_PC)


def space_needed_gb(ctx):
    have = _folder_size(os.path.join(ctx.root, "game")) + _folder_size(ctx.work)
    if os.path.exists(os.path.join(ctx.root, "Sly4Recomp.exe")) and have > 15e9:
        return 1
    return max(BUILD_GB, SPACE_GB - have / 1e9)


def check_pc(ctx):
    win = sys.getwindowsversion()
    if win.major < 10 or platform.machine().upper() != "AMD64":
        raise SetupError("The game needs 64-bit Windows 10 or 11.", BAD_PC)
    if not ctypes.windll.kernel32.IsProcessorFeaturePresent(40):     # AVX2
        raise SetupError("This PC's processor is too old for the game. It needs one with AVX2, "
                         "made from about 2013 on.", BAD_PC)
    memory = memory_gb()[0]
    if memory < MIN_MEMORY_GB:
        raise SetupError(f"The game needs 16 GB of memory, and Windows sees {memory:.0f} GB here.", BAD_PC)
    check_folder(ctx.root)
    if _file_system(ctx.root).upper() in ("FAT", "FAT32"):
        raise SetupError("This drive cannot hold files over 4 GB (it is FAT32). "
                         "Move the setup folder to another drive.", BAD_PC)
    need = space_needed_gb(ctx)
    ctx.need_space(need, "Setup")
    free = shutil.disk_usage(ctx.root).free / 1e9
    return f"This PC is fine. {free:.0f} GB free, {need:.0f} GB needed."


# the player's files ----------------------------------------------------------
def _head(path, what, length=0xA0):
    if not path:
        raise _bad(f"Pick your {what}.")
    if os.path.isdir(path):
        raise _bad(f"That is a folder. Pick the {what} itself.")
    try:
        with open(path, "rb") as f:
            return f.read(length), os.path.getsize(path)
    except OSError as e:
        raise SetupError(f"The {what} cannot be opened. Check that it is still there and pick it again.",
                         BAD_FILES, str(e))


def _other_file(head):
    """What a wrongly picked file looks like, or None."""
    if head.startswith(b"\x7fPKG"):
        return "That is a PlayStation package (the game), not this file."
    if head.startswith(b"SCEUF"):
        return "That is the PS3 firmware file, not this file."
    if head.startswith((b"PK\x03\x04", b"Rar!", b"7z\xbc\xaf")):
        return "That is a zip or other archive. Unpack it first, then pick the file inside."


DISC = ("This is a disc copy of the game. Only the US download version from the PlayStation Store works "
        "(a .pkg file, NPUA80875). Disc copies are not supported.")


def check_pkg(path):
    if path and os.path.isdir(path):
        if any(os.path.exists(os.path.join(path, n)) for n in ("PS3_GAME", "PS3_DISC.SFB")) \
                or os.path.basename(path).upper() == "PS3_GAME":
            raise _bad(DISC)
    if path and path.lower().endswith(".iso"):
        raise _bad(DISC)
    head, size = _head(path, "game package (.pkg)")
    if not head.startswith(b"\x7fPKG"):
        if size > 0x8006:
            with open(path, "rb") as f:
                f.seek(0x8001)
                if f.read(5) == b"CD001":
                    raise _bad(DISC)
        if size == 16:
            raise _bad("That looks like the licence file (.rap). Pick the game package (.pkg) here.")
        raise _bad(_other_file(head) or "That is not a PlayStation 3 package. Pick the game's .pkg file.")
    if len(head) < 0xA0:
        raise _bad("The package is incomplete. Download or copy it again.")
    revision, kind = struct.unpack(">HH", head[4:8])
    total, = struct.unpack(">Q", head[0x18:0x20])
    content = head[0x30:0x60].split(b"\0")[0].decode("ascii", "replace")
    title = content[7:16]
    if content != CONTENT_ID:
        if title == "NPUA80875":
            raise _bad(f"This is an add-on or update ({content}), not the game itself. "
                       "Pick the full game package.")
        if "SLYCOOPER" in content.upper() or "SLY" in content[20:].upper():
            raise _bad(f"This is another region's version of the game ({title}). "
                       "Only the US version (NPUA80875) works.")
        raise _bad(f"This package is something else ({content or 'no id'}). "
                   "Pick Sly Cooper: Thieves in Time, US version (NPUA80875).")
    if kind != 1:
        raise _bad("This package is not for PlayStation 3. Pick the PS3 version of the game.")
    if revision != 0x8000:
        raise _bad("This is a developer (debug) package. Pick the retail package from the PlayStation Store.")
    if size < total:
        raise _bad(f"The package is cut off: {size / 1e9:.1f} of {total / 1e9:.1f} GB. "
                   "Finish downloading or copying it, then pick it again.")
    if total != PKG_SIZE:
        raise _bad("This package has the right name but is not the full game (an update or a different "
                   "release). Pick the full 16.8 GB game package.")
    if size != PKG_SIZE:
        raise _bad("The package has extra data at its end, so it is damaged. Download or copy it again.")
    return "US version, complete"


def check_rap(path):
    if path and path.lower().endswith(".rif"):
        raise _bad("That is a .rif file, which only works on the PS3 it came from. Pick the .rap file.")
    head, size = _head(path, "licence file (.rap)")
    if size != 16:
        raise _bad(_other_file(head) or
                   f"A licence file is exactly 16 bytes, and this one is {size}. Pick the game's .rap file.")
    if os.path.splitext(os.path.basename(path))[0] != CONTENT_ID:
        return f"ok, but its name is not the usual {CONTENT_ID}.rap. If setup rejects it, check you picked the right one."
    return "ok"


def check_pup(path):
    head, size = _head(path, "PS3 firmware file (PS3UPDAT.PUP)", 0x30)
    if not head.startswith(b"SCEUF"):
        raise _bad(_other_file(head) or "That is not a PS3 firmware file. Pick PS3UPDAT.PUP.")
    cut = _bad("The firmware file is cut off. Download PS3UPDAT.PUP again.")
    if len(head) < 0x30:
        raise cut
    count, header, data = struct.unpack(">QQQ", head[0x18:0x30])
    if size < header + data:
        raise cut
    version = None
    if 0 < count <= 64:
        with open(path, "rb") as f:
            f.seek(0x30)
            table = f.read(32 * count)
            for i in range(len(table) // 32):
                entry, offset, length = struct.unpack(">QQQ", table[i * 32:i * 32 + 24])
                if entry == 0x100 and 0 < length <= 16 and offset + length <= size:
                    f.seek(offset)
                    text = f.read(length).decode("ascii", "replace").strip()
                    major, _, minor = text.partition(".")
                    if major.isdigit() and minor.isdigit():
                        version = (int(major), int(minor), text)
    if not version:
        raise _bad("The firmware file is damaged. Download PS3UPDAT.PUP again.")
    if version[:2] < TESTED_FIRMWARE:
        raise _bad(f"This firmware is version {version[2]}. Version 4.93 or newer is needed: "
                   "download the current one from Sony.")
    if version[:2] > TESTED_FIRMWARE:
        return f"version {version[2]} (newer than the tested 4.93; setup will check that it fits)"
    return f"version {version[2]}"
