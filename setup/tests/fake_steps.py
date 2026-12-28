"""Stand-ins for the step modules: small files in the places the real ones use."""
import os
import types

import engine
from common import BAD_FILES, BAD_PC, SetupError


def _write(*parts, data="x"):
    path = os.path.join(*parts)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(data)
    return path


def _bad(path):
    with open(path, "rb") as f:
        return f.read(3) == b"bad"


class Fakes:
    """calls: what ran, in order. during[name](ctx): called inside that step, to fail or cancel there."""

    def __init__(self):
        self.calls, self.during = [], {}
        self.steps = types.SimpleNamespace(
            checks=types.SimpleNamespace(check_pc=self.check_pc, check_pkg=self.check_pkg,
                                         check_rap=self.check_rap, check_pup=self.check_pup),
            fetch_tools=types.SimpleNamespace(run=self.tools),
            game_files=types.SimpleNamespace(run=self.game),
            translate=types.SimpleNamespace(run=self.translate),
            build=types.SimpleNamespace(run=self.build))

    def _call(self, name, ctx=None):
        self.calls.append(name)
        if name in self.during:
            self.during[name](ctx)

    def check_pc(self, ctx):
        self._call("check_pc", ctx)
        return "Your PC can run it."

    def check_pkg(self, path):
        self._call("check_pkg")
        if _bad(path):
            raise SetupError("This is another region's game. You need the US version, NPUA80875.", BAD_FILES)
        return "US version, complete"

    def check_rap(self, path):
        self._call("check_rap")
        if _bad(path):
            raise SetupError("This licence is for another game. Pick the one for NPUA80875.", BAD_FILES)
        return "licence for this game"

    def check_pup(self, path):
        self._call("check_pup")
        if _bad(path):
            raise SetupError("This is not a complete PS3UPDAT.PUP. Download it again.", BAD_FILES)
        return "system software 4.93"

    def tools(self, ctx, accept_licence):
        self._call("tools", ctx)
        if not accept_licence:
            raise SetupError("Tick the licence box first.", BAD_PC)
        _write(ctx.tools, "llvm", "clang.txt")

    def game(self, ctx):
        if ctx.done("fake.game", 1):
            return
        self._call("game", ctx)
        assert ctx.pkg and ctx.rap and ctx.pup
        made = [_write(ctx.root, "game", "PS3_GAME", "USRDIR", "EBOOT.elf"),
                _write(ctx.work, "elf", "EBOOT.elf"), _write(ctx.work, "fw", "libsre.prx")]
        ctx.mark("fake.game", 1, made)

    def translate(self, ctx):
        if ctx.done("fake.translate", 1):
            return
        self._call("translate", ctx)
        ctx.mark("fake.translate", 1, [_write(ctx.work, "lifted", "ppu_recomp_000.cpp")])

    def build(self, ctx):
        if ctx.done("fake.build", engine.version_key()):
            return
        self._call("build", ctx)
        _write(ctx.work, "build", "main.obj")
        ctx.mark("fake.build", engine.version_key(), [_write(ctx.root, "Sly4Recomp.exe"), _write(ctx.root, "libsre_image.bin")])
