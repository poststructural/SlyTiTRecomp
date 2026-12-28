import os
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import checks
from common import BAD_FILES, BAD_PC, SetupError

SIZE = 4096


def pkg(content=checks.CONTENT_ID, revision=0x8000, kind=1, total=SIZE, size=SIZE):
    head = bytearray(0xA0)
    head[:8] = b"\x7fPKG" + struct.pack(">HH", revision, kind)
    head[0x18:0x20] = struct.pack(">Q", total)
    head[0x30:0x30 + len(content)] = content.encode()
    return bytes(head).ljust(size, b"\0")[:size]


def pup(version=b"4.93\n", cut=0):
    head_len = 0x30 + 32
    table = struct.pack(">QQQQ", 0x100, head_len, len(version), 0)
    data = version + b"x" * 100
    head = b"SCEUF\0\0\0" + struct.pack(">QQQQQ", 1, 2, 1, head_len, len(data))
    return (head + table + data)[:head_len + len(data) - cut]


class Files(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = os.path.join(temp.name, "a b é")
        os.mkdir(self.folder)
        patch = mock.patch.object(checks, "PKG_SIZE", SIZE)
        patch.start()
        self.addCleanup(patch.stop)

    def file(self, name, data):
        path = os.path.join(self.folder, name)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def bad(self, check, path, words):
        with self.assertRaises(SetupError) as caught:
            check(path)
        self.assertEqual(caught.exception.code, BAD_FILES)
        self.assertIn(words, caught.exception.message)
        self.assertNotIn("\u2014", caught.exception.message)

    def test_package(self):
        self.assertIn("complete", checks.check_pkg(self.file("g.pkg", pkg())))
        cases = [
            (pkg("EP9000-NPEA00342_00-SLYCOOPERPSN0000"), "region's version of the game (NPEA00342)"),
            (pkg("UP0001-NPUB12345_00-SOMETHINGELSE000"), "NPUB12345"),
            (pkg("UP9000-NPUA80875_00-SLYADDON00000000"), "add-on"),
            (pkg(revision=0), "debug"),
            (pkg(kind=2), "not for PlayStation 3"),
            (pkg(size=SIZE - 100), "cut off"),
            (pkg(total=SIZE - 100, size=SIZE - 100), "not the full game"),
            (pkg(size=SIZE + 1), "extra data"),
            (b"\x7fPKG", "incomplete"),
            (pup(), "firmware"),
            (bytes(16), "licence"),
            (b"PK\x03\x04" + bytes(40), "Unpack it first"),
            (bytes(0x8001) + b"CD001" + bytes(100), "disc copy"),
            (b"hello", "not a PlayStation 3 package"),
        ]
        for data, words in cases:
            with self.subTest(words):
                self.bad(checks.check_pkg, self.file("g.pkg", data), words)
        self.bad(checks.check_pkg, self.file("game.iso", b"x"), "disc copy")
        os.mkdir(os.path.join(self.folder, "PS3_GAME"))
        self.bad(checks.check_pkg, self.folder, "disc copy")
        self.bad(checks.check_pkg, os.path.join(self.folder, "gone.pkg"), "cannot be opened")
        self.bad(checks.check_pkg, None, "Pick your")

    def test_licence(self):
        good = checks.CONTENT_ID + ".rap"
        self.assertEqual(checks.check_rap(self.file(good, bytes(16))), "ok")
        self.assertIn("not the usual", checks.check_rap(self.file("mine.rap", bytes(16))))
        self.bad(checks.check_rap, self.file("x.rif", bytes(152)), ".rif")
        self.bad(checks.check_rap, self.file(good, bytes(32)), "16 bytes")
        self.bad(checks.check_rap, self.file(good, pup()), "firmware")

    def test_firmware(self):
        self.assertEqual(checks.check_pup(self.file("a.PUP", pup())), "version 4.93")
        self.assertIn("newer", checks.check_pup(self.file("a.PUP", pup(b"4.94\n"))))
        self.bad(checks.check_pup, self.file("a.PUP", pup(b"4.55\n")), "version 4.55")
        self.bad(checks.check_pup, self.file("a.PUP", pup(cut=10)), "cut off")
        self.bad(checks.check_pup, self.file("a.PUP", b"SCEUF\0\0\0"), "cut off")
        self.bad(checks.check_pup, self.file("a.PUP", pup(b"junk\n")), "damaged")
        self.bad(checks.check_pup, self.file("a.PUP", b"nope" * 20), "not a PS3 firmware")
        self.bad(checks.check_pup, self.file("a.PUP", pkg()), "package")


class Pc(unittest.TestCase):
    def refused(self, root, words):
        with self.assertRaises(SetupError) as caught:
            checks.check_folder(root)
        self.assertEqual(caught.exception.code, BAD_PC)
        self.assertIn(words, caught.exception.message)

    def test_folders(self):
        checks.check_folder(r"C:\Games\Sly 4 é")
        self.refused(r"C:\Users\x\OneDrive\Sly4", "OneDrive")
        self.refused(r"C:\Users\x\OneDrive - Work\Sly4", "OneDrive")
        self.refused(r"C:\Program Files (x86)\Sly4", "Program Files")
        self.refused("C:\\" + "long\\" * 30, "too long")

    def test_space_shrinks_as_steps_finish(self):
        with tempfile.TemporaryDirectory() as root:
            ctx = mock.Mock(root=root, work=os.path.join(root, "setup-work"))
            self.assertEqual(checks.space_needed_gb(ctx), checks.SPACE_GB)
            with mock.patch.object(checks, "_folder_size", return_value=8e9):
                self.assertEqual(checks.space_needed_gb(ctx), checks.SPACE_GB - 16)
            with mock.patch.object(checks, "_folder_size", return_value=20e9):
                self.assertEqual(checks.space_needed_gb(ctx), checks.BUILD_GB if checks.SPACE_GB - 40 < 8 else 0)

    def test_memory_and_processor(self):
        ctx = mock.Mock(root=r"C:\Games\Sly4")
        with mock.patch.object(checks, "memory_gb", return_value=(8.5, 4)):
            with self.assertRaises(SetupError) as caught:
                checks.check_pc(ctx)
        self.assertIn("16 GB of memory", caught.exception.message)


if __name__ == "__main__":
    unittest.main()
