"""The parts of translate.py that need no game files."""
import os
import shutil
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

import translate  # noqa: E402
from common import BAD_FILES, Ctx, SetupError  # noqa: E402

BCTR = 0x4E800420


def image_with_stubs(*offsets, size=0x1000):
    image = bytearray(size)
    for o in offsets:
        struct.pack_into(">8I", image, o, 1, 2, 3, 4, 5, 6, 7, BCTR)
    return bytes(image)


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


class Stubs(unittest.TestCase):
    def test_table(self):
        got = translate.libsre_stubs(image_with_stubs(0x100, 0x120),
                                     {"lib": {"0xAB01": "0x30000100", "0xCD02": "0x30000120"}})
        self.assertEqual(got, [{"library": "lib", "nid": "0xab01", "stub": "0x30000100"},
                               {"library": "lib", "nid": "0xcd02", "stub": "0x30000120"}])

    def test_not_a_stub(self):
        for where in ("0x30000200", "0x2FFFFFF0", "0x30000FF0", "0x40000000"):
            with self.assertRaises(ValueError):
                translate.libsre_stubs(image_with_stubs(0x100), {"lib": {"0x1": where}})

    def test_fit(self):
        image = image_with_stubs(size=0x30000)
        good = [{"stub": hex(translate.LIBSRE_CODE_END - 32)}]
        parts = b"".join(image[o:o + n] for o, n in translate.LIBSRE_SPU_PARTS)
        sha = translate.hashlib.sha256(parts).hexdigest()
        with mock.patch.object(translate, "LIBSRE_SPU_SHA", sha):
            translate.check_libsre(image, translate.LIBSRE_TOC, good)
            with self.assertRaisesRegex(ValueError, "TOC"):
                translate.check_libsre(image, 0x30000000, good)
            with self.assertRaisesRegex(ValueError, "code ends"):
                translate.check_libsre(image, translate.LIBSRE_TOC, [{"stub": "0x30001000"}])
        with self.assertRaisesRegex(ValueError, "SPU"):
            translate.check_libsre(image, translate.LIBSRE_TOC, good)


class Keys(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(prefix="setup tëst ")
        self.addCleanup(shutil.rmtree, self.d)

    def path(self, name, data=b""):
        p = os.path.join(self.d, *name.split("/"))
        write(p, data)
        return p

    def test_imports_are_followed(self):
        a = self.path("a.py", b"import os\ndef f():\n    from b import x\n")
        b = self.path("lib/b.py", b"import c.d\n")
        c = self.path("lib/c.py", b"import a\n")
        self.path("lib/unused.py")
        found = translate.local_imports(a, [self.d, os.path.join(self.d, "lib")])
        self.assertEqual(found, sorted([a, b, c]))

    def test_key_changes(self):
        data, tool = self.path("data", b"1"), self.path("tool.py", b"1")
        key = translate.part_key([data], [tool], ["--x"])
        self.assertEqual(key, translate.part_key([data], [tool], ["--x"]))
        self.assertNotEqual(key, translate.part_key([data], [tool], ["--y"]))
        for changed in (data, tool):
            write(changed, b"2")
            self.assertNotEqual(key, translate.part_key([data], [tool], ["--x"]))
            write(changed, b"1")

    def test_part_skips_redoes_and_recovers(self):
        ctx = Ctx(os.path.join(self.d, "root"), src=self.d)
        t = translate._Translation(ctx)
        data = self.path("data", b"1")
        tool = self.path("tool.py")
        made = []

        def build(tmp):
            self.assertFalse(os.path.exists(tmp), "a half made folder is removed first")
            write(os.path.join(tmp, "out"), b"made")
            made.append(1)

        def stop(tmp):
            write(os.path.join(tmp, "half"), b"x")
            raise SetupError("stopped")

        def go(b=build):
            t.part("loader", "loader", [data], [tool], b)

        out = os.path.join(ctx.work, "loader", "out")
        go()
        go()
        self.assertEqual(len(made), 1)
        os.remove(out)                                      # an output went missing
        go()
        self.assertEqual(len(made), 2)
        write(data, b"2")                                   # an input changed, then the run stops
        with self.assertRaises(SetupError):
            go(stop)
        write(data, b"1")                                   # back again: still has to be redone
        go()
        self.assertEqual(len(made), 3)
        self.assertEqual(os.listdir(os.path.dirname(out)), ["out"])


class Inputs(unittest.TestCase):
    PRX = b"\x7fELF\x02\x02" + bytes(12) + b"\x00\x15"

    def setUp(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        self.eboot, self.prx = os.path.join(d, "EBOOT.elf"), os.path.join(d, "libsre.prx")

    def refused(self, words, code=None):
        with self.assertRaises(SetupError) as e:
            translate.check_inputs(None, self.eboot, self.prx)
        self.assertIn(words, e.exception.message)
        if code:
            self.assertEqual(e.exception.code, code)

    def test_messages(self):
        self.refused("game program has not been unpacked")
        write(self.eboot, b"another game")
        self.refused("firmware module has not been unpacked")
        write(self.prx, self.PRX)
        self.refused("US version", BAD_FILES)
        with mock.patch.object(translate, "EBOOT_SHA", translate.sha256(self.eboot)):
            translate.check_inputs(None, self.eboot, self.prx)
            write(self.prx, b"SCE\0 still encrypted")
            self.refused("firmware 4.93", BAD_FILES)


class Hooks(unittest.TestCase):
    def read(self, text):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "hooks.txt")
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
            return translate.hooks(path)

    def test_addresses_and_comments(self):
        self.assertEqual(self.read("# replaced\n0x34E4C8  # pad\n\n0060e09c\n"),
                         ["--hook", "0x34E4C8", "--hook", "0x60E09C"])

    def test_empty_or_broken_is_an_error(self):
        for text in ("", "# nothing\n", "0x12 pad\n"):
            with self.assertRaises(SetupError):
                self.read(text)


if __name__ == "__main__":
    unittest.main()
