"""game_files with a made-up package header and a stand-in for RPCS3 (no Sony files)."""
import hashlib
import json
import os
import struct
import sys
import tempfile
import unittest
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import checks
import game_files
from common import BAD_FILES, Cancelled, Ctx, SetupError

REPO = os.path.dirname(os.path.dirname(HERE))

RAP = bytes(range(16))
ELF = b"\x7fELF made-up program"
PRX = b"\x7fELF made-up module"


def psarc():
    """One manifest and one file, both stored in a single block each."""
    names = ["/a.txt"]
    bodies = [zlib.compress("\n".join(names).encode()), zlib.compress(b"hello" * 100)]
    sizes = [len(names[0]), 500]
    toc = 32 + 2 * 30 + 2 * 2
    entries, offset = b"", toc
    for i, (body, size) in enumerate(zip(bodies, sizes)):
        digest = hashlib.md5(names[0].encode()).digest() if i else bytes(16)
        entries += digest + struct.pack(">I", i) + size.to_bytes(5, "big") + offset.to_bytes(5, "big")
        offset += len(body)
    head = struct.pack(">4sI4sIIIII", b"PSAR", 0x10004, b"zlib", toc, 30, 2, 0x10000, 0)
    return head + entries + b"".join(len(b).to_bytes(2, "big") for b in bodies) + b"".join(bodies)


def pkg_header(size=4096):
    head = bytearray(size)
    head[:8] = b"\x7fPKG\x80\x00\x00\x01"
    head[0x18:0x20] = struct.pack(">Q", size)
    head[0x30:0x30 + len(checks.CONTENT_ID)] = checks.CONTENT_ID.encode()
    return bytes(head)


# what the stand-in "installs"
GAME = {"PARAM.SFO": b"sfo", "USRDIR/EBOOT.BIN": b"self" * 10, "USRDIR/Movies/a.bik": b"movie" * 1000,
        "USRDIR/Sly4.psarc.edat": b"E" * 2000}
ARCHIVE = "USRDIR/Sly4.psarc.edat"


class Fake(game_files._Rpcs3):
    """Does what RPCS3 does to files, without RPCS3."""
    calls = []
    archive = psarc()
    game = GAME

    def start(self):
        os.makedirs(self.app, exist_ok=True)
        self.ready = True

    def run(self, args, timeout):
        Fake.calls.append(args[0] + " " + os.path.basename(args[1]))
        source = args[1]
        if args[0] == "--installpkg":
            for name, body in Fake.game.items():
                path = os.path.join(self.app, "dev_hdd0", "game", "NPUA80875", name)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(body)
            return 3221226505
        if args[0] == "--installfw":
            external = os.path.join(self.app, "dev_flash", "sys", "external")
            os.makedirs(external)
            with open(os.path.join(external, "libsre.sprx"), "wb") as f:
                f.write(b"wrapped")
            return 3221226505
        if source.endswith(".sprx"):
            target, body = source[:-5] + ".prx", PRX
        else:
            with open(os.path.join(self.exdata, checks.CONTENT_ID + ".rap"), "rb") as f:
                if f.read() != RAP:
                    return 0
            if source.endswith(".BIN"):
                target, body = source[:-4] + ".elf", ELF
            else:
                target, body = source + ".unedat", Fake.archive
        with open(target, "wb") as f:
            f.write(body)
        return 0


class Run(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = os.path.join(temp.name, "my files é")
        os.mkdir(self.folder)
        self.pkg = self.write("g.pkg", pkg_header())
        self.rap = self.write("l.rap", RAP)
        version = b"4.93\n"
        self.pup = self.write("f.PUP", b"SCEUF\0\0\0" + struct.pack(">QQQQQ", 1, 2, 1, 0x50, len(version))
                              + struct.pack(">QQQQ", 0x100, 0x50, len(version), 0) + version)
        Fake.calls, Fake.archive, Fake.game = [], psarc(), GAME
        for patch in (mock.patch.object(checks, "PKG_SIZE", 4096),
                      mock.patch.object(game_files, "_Rpcs3", Fake),
                      mock.patch.object(game_files, "NEEDED_GB", 0),
                      mock.patch.object(game_files, "UNPACKED_FILES", len(GAME)),
                      mock.patch.object(game_files, "UNPACKED_BYTES", sum(map(len, GAME.values()))),
                      mock.patch.object(game_files, "ARCHIVE_SIZE", len(psarc())),
                      mock.patch.object(game_files, "ELF_SHA256", hashlib.sha256(ELF).hexdigest()),
                      mock.patch.object(game_files, "PRX_SHA256", hashlib.sha256(PRX).hexdigest())):
            patch.start()
            self.addCleanup(patch.stop)
        self.root = os.path.join(self.folder, "install here")
        self.work = os.path.join(self.root, "setup-work")
        self.game = os.path.join(self.root, "game", "PS3_GAME")

    def write(self, name, data):
        path = os.path.join(self.folder, name)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def read(self, *path):
        with open(os.path.join(*path), "rb") as f:
            return f.read()

    def ctx(self, emit=None, **kw):
        given = dict(pkg=self.pkg, rap=self.rap, pup=self.pup, emit=emit)
        given.update(kw)
        return Ctx(self.root, src=REPO, **given)

    def check_result(self):
        made = {os.path.relpath(p, self.game).replace("\\", "/") for p in game_files._files(self.game)}
        self.assertEqual(made, set(GAME) | {"USRDIR/EBOOT.elf"})
        for name, body in GAME.items():
            self.assertEqual(self.read(self.game, name), psarc() if name == ARCHIVE else body, name)
        self.assertEqual(self.read(self.work, "elf", "EBOOT.elf"), ELF)
        self.assertEqual(self.read(self.work, "fw", "libsre.prx"), PRX)
        self.assertFalse(os.path.exists(os.path.join(self.work, "rpcs3-temp")))
        self.assertFalse(os.path.exists(self.game + ".old"))

    def test_whole_step_then_nothing_to_do(self):
        game_files.run(self.ctx())
        self.check_result()
        self.assertEqual(self.read(self.pkg), pkg_header())        # only ever read
        Fake.calls = []
        game_files.run(self.ctx(pkg=None, rap=None, pup=None))
        self.assertEqual(Fake.calls, [])

    def fails(self, words, **kw):
        with self.assertRaises(SetupError) as caught:
            game_files.run(self.ctx(**kw))
        self.assertEqual(caught.exception.code, BAD_FILES)
        self.assertIn(words, caught.exception.message)
        self.assertFalse(os.path.exists(os.path.join(self.work, "rpcs3-temp")))

    def test_wrong_licence_is_found_before_the_archive(self):
        self.fails(game_files.WRONG_LICENCE, rap=self.write("bad.rap", bytes(16)))
        self.assertEqual(Fake.calls, ["--installpkg g.pkg", "--decrypt EBOOT.BIN"])
        self.assertFalse(os.path.exists(self.game))

    def test_half_unpacked(self):
        Fake.game = {k: v for k, v in GAME.items() if not k.endswith(".bik")}
        self.fails("did not unpack completely")

    def cancel_at(self, message):
        def emit(event):
            if event["type"] == "message" and event["text"].startswith(message):
                ctx.cancel()
        ctx = self.ctx(emit)
        with self.assertRaises(Cancelled):
            game_files.run(ctx)
        self.assertFalse(os.path.exists(os.path.join(self.work, "rpcs3-temp")))

    def test_stop_and_go_on(self):
        self.cancel_at("Decrypting")
        self.cancel_at("Checking the game's archive")
        Fake.calls = []
        game_files.run(self.ctx())
        self.check_result()
        # the two small results were kept
        self.assertEqual(Fake.calls, ["--installpkg g.pkg", "--decrypt Sly4.psarc.edat"])

    def damage(self):
        os.remove(os.path.join(self.game, "USRDIR", "Movies", "a.bik"))

    def test_damaged_game_is_made_again(self):
        game_files.run(self.ctx())
        self.damage()
        game_files.run(self.ctx())
        self.check_result()

    def test_old_game_stays_until_the_new_one_is_ready(self):
        game_files.run(self.ctx())
        self.damage()
        Fake.archive = b"PSAR" + bytes(len(psarc()) - 4)
        self.fails("did not decrypt correctly")
        self.assertEqual(self.read(self.game, "PARAM.SFO"), b"sfo")

    def test_stopped_while_swapping_folders(self):
        game_files.run(self.ctx())
        os.replace(self.game, self.game + ".old")
        Fake.calls = []
        game_files.run(self.ctx())
        self.assertEqual(Fake.calls, [])
        self.check_result()

    def test_stopped_after_the_folder_was_moved(self):
        game_files.run(self.ctx())
        state = self.ctx()._state()
        del state["game_files"]
        with open(os.path.join(self.work, "state.json"), "w") as f:
            json.dump(state, f)
        Fake.calls = []
        game_files.run(self.ctx(pkg=None, rap=None, pup=None))
        self.assertEqual(Fake.calls, [])
        self.assertTrue(self.ctx().done("game_files", game_files.KEY))


if __name__ == "__main__":
    unittest.main()
