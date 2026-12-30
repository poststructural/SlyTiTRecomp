"""Unpack a .7z with nothing but Python.

Windows' own tar.exe reads .7z only when it was built with LZMA, and on some PCs it was not ("LZMA codec
is unsupported"). Python's lzma module has the decoders; this file reads the container around them. It
covers what the archives setup downloads use: LZMA, LZMA2, stored data and the x86 filter BCJ2. Anything
else, such as encryption, raises BadArchive. Every file's CRC is checked.

Written from 7-Zip's public format description (7zFormat.txt) and Bcj2.c, both public domain.
"""
import io
import lzma
import os
import re
import struct
import zlib

MAGIC = b"7z\xbc\xaf\x27\x1c"
END, HEADER, _, _, STREAMS, FILES, PACK, UNPACK, SUBSTREAMS, SIZE, CRC, FOLDER, UNPACK_SIZE, \
    NUM_UNPACK, EMPTY_STREAM, EMPTY_FILE, ANTI, NAMES = range(18)
ENCODED = 23
STORED, LZMA1, LZMA2, BCJ2 = b"\0", b"\x03\x01\x01", b"\x21", b"\x03\x03\x01\x1b"
BLOCK = 1 << 20


class BadArchive(Exception):
    pass


class _Reader:
    def __init__(self, data):
        self.f = io.BytesIO(data)

    def read(self, n):
        data = self.f.read(n)
        if len(data) != n:
            raise BadArchive("the file list is cut short")
        return data

    def byte(self):
        return self.read(1)[0]

    def number(self):
        first, value = self.byte(), 0
        for i in range(8):
            mask = 0x80 >> i
            if not first & mask:
                return value | (first & (mask - 1)) << (8 * i)
            value |= self.byte() << (8 * i)
        return value

    def bits(self, n):
        data = self.read((n + 7) // 8)
        return [bool(data[i // 8] & 0x80 >> i % 8) for i in range(n)]

    def crcs(self, n):
        known = [True] * n if self.byte() else self.bits(n)
        return [struct.unpack("<I", self.read(4))[0] if k else None for k in known]

    def expect(self, kind):
        got = self.byte()
        if got != kind:
            raise BadArchive(f"unexpected part {got} in the file list")


class _Folder:
    """How one block is packed: coders whose inputs are packed streams or other coders' outputs."""
    def __init__(self, r):
        self.coders, first = [], 0                  # (method, properties, its first input, its inputs)
        for _ in range(r.number()):
            flags = r.byte()
            method = r.read(flags & 15)
            inputs, outputs = (r.number(), r.number()) if flags & 0x10 else (1, 1)
            if inputs != (4 if method == BCJ2 else 1) or outputs != 1 or flags & 0x80:
                raise BadArchive(f"method {method.hex()} is not supported")
            self.coders.append((method, r.read(r.number()) if flags & 0x20 else b"", first, inputs))
            first += inputs
        if not self.coders:
            raise BadArchive("a block without a method")
        self.fed_by = {}                            # input -> the coder whose output it is
        for _ in range(len(self.coders) - 1):
            i = r.number()
            self.fed_by[i] = r.number()
        count = first - len(self.fed_by)
        free = [i for i in range(first) if i not in self.fed_by]
        self.packed = [r.number() for _ in range(count)] if count > 1 else free     # inputs, in file order
        mains = [i for i in range(len(self.coders)) if i not in self.fed_by.values()]
        if sorted(self.packed) != free or len(mains) != 1 or max(self.fed_by.values(), default=0) >= len(self.coders):
            raise BadArchive("a block is put together in a way that is not supported")
        self.main = mains[0]                        # the coder that gives the files


def _streams(r):
    """[(folder, its coders' unpacked sizes, [(offset, size) packed], [(size, crc) of each file in it])]"""
    offset, packed, folders, sizes, crcs, parts = 0, [], [], [], [], None
    kind = r.byte()
    if kind == PACK:
        offset, count = r.number(), r.number()
        while (kind := r.byte()) != END:
            if kind == SIZE:
                packed = [r.number() for _ in range(count)]
            elif kind == CRC:
                r.crcs(count)
            else:
                raise BadArchive(f"unexpected part {kind} in the file list")
        kind = r.byte()
    if kind == UNPACK:
        r.expect(FOLDER)
        count = r.number()
        if r.byte():
            raise BadArchive("an external file list is not supported")
        folders = [_Folder(r) for _ in range(count)]
        r.expect(UNPACK_SIZE)
        sizes = [[r.number() for _ in f.coders] for f in folders]
        crcs = [None] * count
        while (kind := r.byte()) != END:
            if kind != CRC:
                raise BadArchive(f"unexpected part {kind} in the file list")
            crcs = r.crcs(count)
        kind = r.byte()
    whole = [s[f.main] for f, s in zip(folders, sizes)]
    if kind == SUBSTREAMS:
        counts, kind = [1] * len(folders), r.byte()
        if kind == NUM_UNPACK:
            counts, kind = [r.number() for _ in folders], r.byte()
        lengths = []
        for n, total in zip(counts, whole):
            some = [r.number() for _ in range(n - 1)] if kind == SIZE else []
            if n and len(some) != n - 1:
                raise BadArchive("file sizes are missing")
            lengths.append(some + [total - sum(some)] if n else [])
        if kind == SIZE:
            kind = r.byte()
        known = [n == 1 and c is not None for n, c in zip(counts, crcs)]
        sums = [None] * sum(n for n, k in zip(counts, known) if not k)
        while kind != END:
            if kind != CRC:
                raise BadArchive(f"unexpected part {kind} in the file list")
            sums = r.crcs(len(sums))
            kind = r.byte()
        sums = iter(sums)
        parts = [[(s, crc if k else next(sums)) for s in ls] for ls, k, crc in zip(lengths, known, crcs)]
        kind = r.byte()
    if kind != END:
        raise BadArchive(f"unexpected part {kind} in the file list")
    if len(packed) != sum(len(f.packed) for f in folders):
        raise BadArchive("the blocks are stored in a way that is not supported")
    if parts is None:
        parts = [[(w, c)] for w, c in zip(whole, crcs)]
    blocks, packed = [], iter(packed)
    for folder, size, part in zip(folders, sizes, parts):
        places = []
        for _ in folder.packed:
            places.append((offset, next(packed)))
            offset += places[-1][1]
        blocks.append((folder, size, places, part))
    return blocks


def _decoder(method, properties):
    try:
        if method == LZMA1:
            d = properties[0]
            one = dict(id=lzma.FILTER_LZMA1, lc=d % 9, lp=d // 9 % 5, pb=d // 45,
                       dict_size=max(4096, struct.unpack("<I", properties[1:5])[0]))
        elif method == LZMA2:
            b = properties[0]
            one = dict(id=lzma.FILTER_LZMA2, dict_size=0xFFFFFFFF if b == 40 else (2 | b & 1) << (b // 2 + 11))
        else:
            raise BadArchive(f"method {method.hex()} is not supported")
    except (IndexError, struct.error):
        raise BadArchive("a block's settings are damaged")
    return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[one])


def _packed(f, place):
    offset, left = place
    while left:
        f.seek(32 + offset)                         # every time: BCJ2 reads four streams of one file
        data = f.read(min(BLOCK, left))
        if not data:
            raise BadArchive("the archive is cut short")
        offset, left = offset + len(data), left - len(data)
        yield data


def _unpacked(decoder, source, size):
    while size:
        data = next(source, b"") if decoder.needs_input else b""
        out = decoder.decompress(data, min(BLOCK, size))
        if not out and not data:
            raise BadArchive("a block ends too early")
        size -= len(out)
        yield out


def _chunks(f, block, check=lambda: None):
    """The unpacked bytes of one block, in pieces."""
    folder, sizes, places, _ = block

    def feed(i):
        return output(folder.fed_by[i]) if i in folder.fed_by else _packed(f, places[folder.packed.index(i)])

    def output(coder):
        method, properties, first, _ = folder.coders[coder]
        if method == STORED:
            return feed(first)
        if method == BCJ2:
            return _bcj2(*(b"".join(feed(first + n)) for n in range(4)), sizes[coder], check)
        return _unpacked(_decoder(method, properties), feed(first), sizes[coder])
    return output(folder.main)


BRANCH = re.compile(rb"[\xe8\xe9]|\x0f[\x80-\x8f]")      # x86 call, jump, and jump on condition


def _bcj2(main, calls, jumps, coded, size, check):
    """Undo BCJ2. The targets of calls and jumps are kept apart, as addresses rather than distances;
    a bit from a range coder says for each branch whether its target was taken out."""
    chance = [1024] * 258
    code, span, at = int.from_bytes(coded[1:5], "big"), 0xFFFFFFFF, 5
    where = {True: 0, False: 0}                     # how far calls and jumps have been read
    out, done, start, last = bytearray(), 0, 0, 0   # last: the byte before main[start]
    while True:
        if last == 0x0F and 0x80 <= main[start:start + 1].ljust(1)[0] <= 0x8F:
            end = start + 1
        else:
            m = BRANCH.search(main, start)
            if not m:
                break
            end = m.end()
        byte = main[end - 1]
        before = main[end - 2] if end - 2 >= start else last
        which = before if byte == 0xE8 else 256 if byte == 0xE9 else 257
        out += main[start:end]
        start, last = end, byte
        if done + len(out) >= size:
            break
        c = chance[which]
        bound = (span >> 11) * c
        taken = code >= bound
        if taken:
            code, span = code - bound, span - bound
            chance[which] = c - (c >> 5)
        else:
            span = bound
            chance[which] = c + (2048 - c >> 5)
        if span < 1 << 24:
            code, span, at = code << 8 | (coded[at] if at < len(coded) else 0), span << 8, at + 1
        if taken:
            call = byte == 0xE8
            i = where[call]
            target = (calls if call else jumps)[i:i + 4]
            if len(target) != 4:
                raise BadArchive("a block ends too early")
            where[call] = i + 4
            value = int.from_bytes(target, "big") - (done + len(out) + 4) & 0xFFFFFFFF
            out += value.to_bytes(4, "little")
            last = value >> 24
        if len(out) >= BLOCK:
            check()
            done += len(out)
            yield bytes(out)
            out.clear()
    out += main[start:]
    if done + len(out) < size:
        raise BadArchive("a block ends too early")
    yield bytes(out[:size - done])


def _header(f):
    start = f.read(32)
    if len(start) != 32 or start[:6] != MAGIC or zlib.crc32(start[12:]) != struct.unpack("<I", start[8:12])[0]:
        raise BadArchive("this is not a .7z file, or it is damaged")
    offset, size, crc = struct.unpack("<QQI", start[12:])
    f.seek(32 + offset)
    data = f.read(size)
    while True:
        if len(data) != size or crc is not None and zlib.crc32(data) != crc:
            raise BadArchive("the file list is damaged")
        r = _Reader(data)
        kind = r.byte()
        if kind == HEADER:
            return r
        if kind != ENCODED:
            raise BadArchive("the file list is damaged")
        block, = _streams(r)
        size, crc = block[3][0]
        data = b"".join(_chunks(f, block))


def _entries(r):
    """(blocks, [(name, whether it has data, whether it is a folder)])"""
    kind, blocks = r.byte(), []
    if kind == STREAMS:
        blocks, kind = _streams(r), r.byte()
    if kind != FILES:
        raise BadArchive(f"unexpected part {kind} in the file list")
    count = r.number()
    names, empty, plain = [], [False] * count, []
    while (kind := r.number()) != END:
        size = r.number()
        p = _Reader(r.read(size))
        if kind == EMPTY_STREAM:
            empty = p.bits(count)
        elif kind == EMPTY_FILE:
            plain = p.bits(sum(empty))
        elif kind == NAMES:
            if p.byte():
                raise BadArchive("an external file list is not supported")
            names = p.f.read().decode("utf-16-le").split("\0")[:-1]
    if len(names) != count:
        raise BadArchive("the file list is damaged")
    plain = iter(plain or [False] * sum(empty))
    return blocks, [(n, not e, e and not next(plain)) for n, e in zip(names, empty)]


def _target(into, name):
    parts = name.replace("\\", "/").split("/")
    if any(p in ("", ".", "..") or ":" in p for p in parts):
        raise BadArchive(f"a file has a name that is not safe: {name}")
    return os.path.join(into, *parts)


def unpack(archive, into, check=lambda: None):
    """Unpack everything in archive into the folder into. check() is called often and may raise to stop."""
    try:
        with open(archive, "rb") as f:
            blocks, entries = _entries(_header(f))
            for name, _, folder in entries:
                out = _target(into, name)
                os.makedirs(out if folder else os.path.dirname(out), exist_ok=True)
            for name, data, folder in entries:
                if not data and not folder:
                    open(_target(into, name), "wb").close()
            names = [name for name, data, _ in entries if data]
            if len(names) != sum(len(b[3]) for b in blocks):
                raise BadArchive("the file list does not fit the data")
            names = iter(names)
            for block in blocks:
                have, chunks = memoryview(b""), _chunks(f, block, check)
                for size, crc in block[3]:
                    name, seen = next(names), 0
                    with open(_target(into, name), "wb") as out:
                        while size:
                            check()
                            if not have:
                                have = memoryview(next(chunks))
                                continue
                            piece, have = have[:size], have[size:]
                            out.write(piece)
                            seen, size = zlib.crc32(piece, seen), size - len(piece)
                    if crc is not None and seen != crc:
                        raise BadArchive(f"{name} is damaged")
    except (lzma.LZMAError, StopIteration, UnicodeError, IndexError, ValueError) as e:
        raise BadArchive(f"damaged: {e}")
