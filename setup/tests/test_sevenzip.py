import lzma
import os
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import sevenzip

LZMA2 = [dict(id=lzma.FILTER_LZMA2, dict_size=1 << 20)]
LZMA1 = [dict(id=lzma.FILTER_LZMA1, dict_size=1 << 20, lc=3, lp=0, pb=2)]
LZMA1_COPY = b"\x23\x03\x01\x01\x05\x5d" + struct.pack("<I", 1 << 20)


def number(n):
    return bytes([n]) if n < 0x80 else b"\xff" + struct.pack("<Q", n)


def raw(data, filters):
    return lzma.compress(data, lzma.FORMAT_RAW, filters=filters)


def archive(streams, folder, sizes, files, flip=None):
    """A .7z with one block. files: [(name, data or None for a folder)]"""
    full = [d for _, d in files if d]
    names = b"\0" + b"".join(n.encode("utf-16-le") + b"\0\0" for n, _ in files)
    empty = bytearray((len(files) + 7) // 8)
    plain = bytearray((len(files) + 7) // 8)
    j = 0
    for i, (_, d) in enumerate(files):
        if not d:
            empty[i // 8] |= 0x80 >> i % 8
            if d is not None:
                plain[j // 8] |= 0x80 >> j % 8
            j += 1
    h = b"\x01\x04\x06" + number(0) + number(len(streams)) + b"\x09" + b"".join(number(len(s)) for s in streams)
    h += b"\0\x07\x0b\x01\0" + folder + b"\x0c" + b"".join(map(number, sizes)) + b"\0"
    h += b"\x08\x0d" + number(len(full))
    if len(full) > 1:
        h += b"\x09" + b"".join(number(len(d)) for d in full[:-1])
    h += b"\x0a\x01" + b"".join(struct.pack("<I", zlib.crc32(d)) for d in full) + b"\0\0"
    h += b"\x05" + number(len(files))
    if j:
        n = (j + 7) // 8
        h += b"\x0e" + number(len(empty)) + empty + b"\x0f" + number(n) + plain[:n]
    h += b"\x11" + number(len(names)) + names + b"\0\0"
    body = bytearray(b"".join(streams))
    if flip is not None:
        body[flip] ^= 1
    start = struct.pack("<QQI", len(body), len(h), zlib.crc32(h))
    return sevenzip.MAGIC + b"\0\4" + struct.pack("<I", zlib.crc32(start)) + start + bytes(body) + h


def bcj2(data):
    """The four streams of BCJ2 for data, with every branch's target taken out when it can be."""
    main, calls, jumps, rc = bytearray(), bytearray(), bytearray(), bytearray()
    chance, low, span, last, i = [1024] * 258, 0, 0xFFFFFFFF, 0, 0
    pending = []                                    # the coder's output as one number, for the carry
    while i < len(data):
        b = data[i]
        main.append(b)
        i += 1
        if b not in (0xE8, 0xE9) and not (last == 0x0F and b & 0xF0 == 0x80):
            last = b
            continue
        which = last if b == 0xE8 else 256 if b == 0xE9 else 257
        last = b
        if i == len(data):
            break
        take = i + 4 <= len(data)
        bound = (span >> 11) * chance[which]
        if take:
            low, span = low + bound, span - bound
            chance[which] -= chance[which] >> 5
            target = int.from_bytes(data[i:i + 4], "little") + i + 4 & 0xFFFFFFFF
            (calls if b == 0xE8 else jumps).extend(target.to_bytes(4, "big"))
            last = data[i + 3]
            i += 4
        else:
            span = bound
            chance[which] += 2048 - chance[which] >> 5
        if span < 1 << 24:
            low, span = low << 8, span << 8
            pending.append(1)
    return bytes(main), bytes(calls), bytes(jumps), low.to_bytes(5 + len(pending), "big")


class Unpack(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="7z t é ")
        self.addCleanup(tmp.cleanup)
        self.file, self.out = os.path.join(tmp.name, "a.7z"), os.path.join(tmp.name, "out")

    def unpack(self, data, **kw):
        with open(self.file, "wb") as f:
            f.write(data)
        sevenzip.unpack(self.file, self.out, **kw)

    def got(self, *name):
        with open(os.path.join(self.out, *name), "rb") as f:
            return f.read()

    def lzma2(self, files, **kw):
        data = b"".join(d for _, d in files if d)
        return archive([raw(data, LZMA2)], b"\x01\x21\x21\x01\x10", [len(data)], files, **kw)

    def test_files_folders_and_empty_files(self):
        big = bytes(range(256)) * 9000              # more than one piece
        self.unpack(self.lzma2([("dir", None), ("dir/a é.txt", b"hello"), ("empty", b""), ("big", big)]))
        self.assertEqual(self.got("dir", "a é.txt"), b"hello")
        self.assertEqual(self.got("empty"), b"")
        self.assertEqual(self.got("big"), big)
        self.assertTrue(os.path.isdir(os.path.join(self.out, "dir")))

    def test_lzma1_and_stored(self):
        self.unpack(archive([raw(b"abc" * 99, LZMA1)], b"\x01" + LZMA1_COPY, [297], [("x", b"abc" * 99)]))
        self.assertEqual(self.got("x"), b"abc" * 99)
        self.unpack(archive([b"abc"], b"\x01\x01\x00", [3], [("x", b"abc")]))
        self.assertEqual(self.got("x"), b"abc")

    def test_bcj2(self):
        """The way 7-Zip packs programs, and so RPCS3."""
        code = bytearray()
        for i in range(60000):
            code += [b"\x90\x55", b"\xe8" + struct.pack("<I", i * 7), b"\xe9" + struct.pack("<i", -i),
                     b"\x0f\x84" + struct.pack("<I", i), b"\xe8\x01\x02\x03\x0f\x85\x01\x00\x00\x00", b"\x0f"][i * i % 6]
        for tail in (b"", b"\xe8", b"\xe9\x01\x02", b"\x0f\x80"):
            data = bytes(code) + tail
            main, calls, jumps, rc = bcj2(data)
            self.assertGreater(len(calls), 1000)
            coders = b"\x02" + b"\x21\x21\x01\x10" + b"\x14\x03\x03\x01\x1b\x04\x01"
            # input 0 is LZMA2's; 1 to 4 are BCJ2's, and its first one reads coder 0
            self.unpack(archive([raw(main, LZMA2), calls, jumps, rc], coders + b"\x01\x00" + b"\x00\x02\x03\x04",
                                [len(main), len(data)], [("p.exe", data)]))
            self.assertEqual(self.got("p.exe"), data)

    def test_damage_is_found(self):
        good = self.lzma2([("a", os.urandom(5000))], flip=2500)
        self.assertRaises(sevenzip.BadArchive, self.unpack, good)
        good = self.lzma2([("a", b"hello")])
        for bad in (b"", b"not a 7z", good[:-3], good[:40]):
            self.assertRaises(sevenzip.BadArchive, self.unpack, bad)

    def test_names_that_leave_the_folder(self):
        for name in ("../a", "a/../../b", "C:/a", "/a", "a\\..\\..\\b"):
            self.assertRaises(sevenzip.BadArchive, self.unpack, self.lzma2([(name, b"x")]))

    def test_unknown_method(self):
        with self.assertRaisesRegex(sevenzip.BadArchive, "06f10701"):
            self.unpack(archive([b"abc"], b"\x01\x04\x06\xf1\x07\x01", [3], [("x", b"abc")]))

    def test_can_be_stopped(self):
        def stop():
            raise KeyboardInterrupt
        self.assertRaises(KeyboardInterrupt, self.unpack, self.lzma2([("a", b"hello")]), check=stop)


if __name__ == "__main__":
    unittest.main()
