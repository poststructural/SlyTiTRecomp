import os
import re
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import build
import fetch_tools
from common import BAD_PC, Ctx, SetupError


def put(path, text="x"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


class Build(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="build t é ")
        self.addCleanup(self.tmp.cleanup)
        root = self.tmp.name
        self.ctx = Ctx(os.path.join(root, "my root"), src=os.path.join(root, "src"), jobs=4)
        where = build.folders(self.ctx)
        for path in (os.path.join(where["port"], "CMakeLists.txt"), os.path.join(where["ps3recomp"], "CMakeLists.txt"),
                     os.path.join(where["sdl3"], "lib", "SDL3-static.lib"), os.path.join(where["lifted"], "ppu_recomp.h"),
                     os.path.join(where["libsre"], "libsre_exports.inc"),
                     os.path.join(where["spu"], "sly4_spu_register.c"), where["image"]):
            put(path)
        self.tools = fetch_tools.paths(self.ctx)
        for p in (self.tools["cmake"], self.tools["ninja"]):
            put(p)
        self.ctx.need_space = lambda *a: None
        self.ninja_runs = []
        self.ninja_results = [(0, "")]

        def fake(cmd, log, env=None, line=None, ok=(0,), **kw):
            self.assertNotIn("Program Files", env["PATH"])
            self.assertNotIn("INCLUDE", env)
            if cmd[0] != self.tools["ninja"]:
                return 0
            code, text = self.ninja_results[min(len(self.ninja_runs), len(self.ninja_results) - 1)]
            self.ninja_runs.append(cmd[-1])
            line(text)
            if code == 0:
                for n in (build.EXE, build.IMAGE):
                    put(os.path.join(self.ctx.work, "build", n), n)
            return code

        self.ctx.run = fake

    def test_built_files_land_in_root_and_the_next_run_skips(self):
        build.run(self.ctx)
        for n in (build.EXE, build.IMAGE):
            self.assertTrue(os.path.isfile(os.path.join(self.ctx.root, n)), n)
        build.run(self.ctx)
        self.assertEqual(len(self.ninja_runs), 1)
        put(os.path.join(build.folders(self.ctx)["port"], "main.cpp"), "new")
        build.run(self.ctx)
        self.assertEqual(len(self.ninja_runs), 2)

    def test_out_of_memory_is_tried_again_with_fewer_jobs(self):
        self.ninja_results = [(1, "LLVM ERROR: out of memory"), (0, "")]
        build.run(self.ctx)
        self.assertEqual(self.ninja_runs, [4, 2])

    def test_out_of_memory_twice(self):
        self.ninja_results = [(1, "LLVM ERROR: out of memory")]
        with self.assertRaises(SetupError) as e:
            build.run(self.ctx)
        self.assertEqual((self.ninja_runs, e.exception.code), ([4, 2], BAD_PC))

    def test_other_failure_names_the_log(self):
        self.ninja_results = [(1, "error: nope")]
        with self.assertRaises(SetupError) as e:
            build.run(self.ctx)
        self.assertIn("build.log", e.exception.message)
        self.assertEqual(self.ninja_runs, [4])

    def test_missing_source_file(self):
        os.remove(os.path.join(build.folders(self.ctx)["sdl3"], "lib", "SDL3-static.lib"))
        with self.assertRaises(SetupError):
            build.run(self.ctx)

    def test_toolchain_keeps_to_our_files(self):
        text = build.toolchain(self.tools)
        self.assertNotIn("Program Files", text)
        self.assertEqual(len(re.findall(r'/winsysroot[ :]', text)), 3)      # C, C++, linker


if __name__ == "__main__":
    unittest.main()
