import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock
import urllib.error

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), HERE]

import engine
from common import BAD_FILES, BAD_PC, CANCELLED, FAILED, NO_NETWORK, OK, Ctx, SetupError
from fake_steps import Fakes


def raiser(error):
    def go(_ctx):
        raise error
    return go


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def junction(link, target):
    subprocess.run(["cmd", "/c", "mklink", "/J", link, target], check=True, capture_output=True)


class Base(unittest.TestCase):
    def setUp(self):
        self.base = tempfile.mkdtemp(prefix="it's (a) & füll ")
        self.addCleanup(shutil.rmtree, self.base, ignore_errors=True)
        self.root = os.path.join(self.base, "root")
        os.mkdir(self.root)
        self.work = os.path.join(self.root, "setup-work")
        self.files = {k: self.put(f"my {k}.bin", "good") for k in ("pkg", "rap", "pup")}
        self.fakes = Fakes()
        self.events = []

    def put(self, name, text, folder=None):
        path = os.path.join(folder or self.base, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def run_setup(self, files=True, **options):
        options.setdefault("accept_licence", True)
        if files:
            options = {**self.files, **options}
        self.events.clear()
        self.fakes.calls.clear()
        return engine.Setup(root=self.root, steps=self.fakes.steps, emit=self.events.append, jobs=1, **options).run()

    def last(self):
        return self.events[-1]


ALL = ["check_pc", "check_pkg", "check_rap", "check_pup", "tools", "game", "translate", "build"]


class Order(Base):
    def test_order_tidy_and_done(self):
        self.assertEqual(self.run_setup(), OK)
        self.assertEqual(self.fakes.calls, ALL)
        self.assertEqual(self.last()["type"], "done")
        self.assertEqual(sorted(os.listdir(self.work)),
                         ["elf", "fw", "inputs.json", "lock", "logs", "state.json"])
        self.assertTrue(engine.is_installed(self.root))
        overall = [e["overall"] for e in self.events if e["type"] == "progress"]
        self.assertEqual(overall, sorted(overall))
        self.assertEqual(overall[-1], 1.0)

    def test_installed_runs_nothing_and_needs_no_files(self):
        self.run_setup()
        for path in self.files.values():
            os.remove(path)
        self.assertEqual(self.run_setup(files=False), OK)
        self.assertEqual(self.fakes.calls, [])

    def test_resume_without_the_players_files(self):
        self.fakes.during["build"] = raiser(SetupError("no compiler", FAILED))
        self.assertEqual(self.run_setup(), FAILED)
        self.assertFalse(engine.is_installed(self.root))
        self.assertFalse(engine.needs_files(self.root))
        for path in self.files.values():
            os.remove(path)
        self.fakes.during.clear()
        self.assertEqual(self.run_setup(files=False), OK)
        self.assertEqual(self.fakes.calls, ["check_pc", "tools", "build"])

    def test_paths_are_remembered(self):
        self.fakes.during["game"] = raiser(SetupError("stop", FAILED))
        self.run_setup()
        self.assertEqual(engine.remembered(self.root), self.files)
        self.fakes.during.clear()
        self.assertEqual(self.run_setup(files=False), OK)

    def test_a_newer_zip_is_built_without_the_players_files(self):
        self.run_setup()
        self.assertFalse(engine.is_update(self.root))
        for path in self.files.values():
            os.remove(path)
        with unittest.mock.patch.object(engine, "version_key", lambda: "newer"):
            self.assertTrue(engine.is_update(self.root))
            self.assertEqual(self.run_setup(files=False), OK)
            self.assertEqual(self.fakes.calls, ["check_pc", "tools", "translate", "build"])
            self.assertTrue(engine.is_installed(self.root))

    def test_keep_work(self):
        self.assertEqual(self.run_setup(keep_work=True), OK)
        self.assertTrue(os.path.isdir(os.path.join(self.work, "build")))

    def test_again_redoes_everything(self):
        self.run_setup()
        self.assertEqual(self.run_setup(again=True), OK)
        self.assertEqual(self.fakes.calls, ALL)

    def test_again_with_a_bad_file_keeps_the_game(self):
        self.run_setup()
        self.put("my pkg.bin", "bad")
        self.assertEqual(self.run_setup(again=True), BAD_FILES)
        self.assertTrue(engine.is_installed(self.root))

    def test_saves_and_settings_are_left_alone(self):
        save = self.put("saves/savedata/a", "mine", self.root)
        ini = self.put("settings.ini", "mine", self.root)
        self.run_setup()
        self.run_setup(again=True)
        self.assertEqual((read(save), read(ini)), ("mine", "mine"))


class ExitCodes(Base):
    def test_missing_file(self):
        self.assertEqual(self.run_setup(pkg=None), BAD_FILES)
        self.assertIn(".pkg", self.last()["message"])
        self.assertNotIn("tools", self.fakes.calls)

    def test_wrong_file(self):
        self.put("my rap.bin", "bad")
        self.assertEqual(self.run_setup(), BAD_FILES)
        self.assertEqual(self.last()["code"], BAD_FILES)
        self.assertTrue(os.path.isfile(self.last()["log"]))

    def test_bad_pc_and_licence(self):
        self.assertEqual(self.run_setup(accept_licence=False), BAD_PC)

    def test_no_network(self):
        self.fakes.during["tools"] = raiser(urllib.error.URLError("unreachable"))
        self.assertEqual(self.run_setup(), NO_NETWORK)

    def test_disk_full(self):
        self.fakes.during["translate"] = raiser(OSError(28, "No space left on device"))
        self.assertEqual(self.run_setup(), BAD_PC)

    def test_a_bug_is_one_sentence_and_a_log(self):
        self.fakes.during["translate"] = raiser(KeyError("secret_internal"))
        self.assertEqual(self.run_setup(), FAILED)
        self.assertNotIn("secret_internal", self.last()["message"])
        self.assertIn("translating the game's code", self.last()["message"])
        self.assertIn("Traceback", read(self.last()["log"]))

    def test_build_that_made_nothing(self):
        self.fakes.steps.build.run = lambda ctx: None
        self.assertEqual(self.run_setup(), FAILED)
        self.assertFalse(engine.is_installed(self.root))

    def test_cancel_between_and_inside_steps(self):
        setups = []

        def cancel(ctx):
            setups[0].cancel()
            ctx.progress(0.5)

        self.fakes.during["translate"] = cancel
        setups.append(engine.Setup(root=self.root, steps=self.fakes.steps, emit=self.events.append,
                                   accept_licence=True, jobs=1, **self.files))
        self.assertEqual(setups[0].run(), CANCELLED)
        self.assertEqual(self.last()["code"], CANCELLED)
        self.assertNotIn("build", self.fakes.calls)
        self.fakes.during.clear()
        self.assertEqual(self.run_setup(), OK)

    def test_cancel_before_start(self):
        setup = engine.Setup(root=self.root, steps=self.fakes.steps, **self.files)
        setup.cancel()
        self.assertEqual(setup.run(), CANCELLED)
        self.assertEqual(self.fakes.calls, [])

    def test_cancel_ends_a_running_program(self):
        setup = None

        def long_program(ctx):
            ctx.run([ctx.py, "-c", "import time; print('up', flush=True); time.sleep(60)"], "x.log",
                    line=lambda _: setup.cancel())

        self.fakes.during["build"] = long_program
        setup = engine.Setup(root=self.root, steps=self.fakes.steps, accept_licence=True, jobs=1, **self.files)
        self.assertEqual(setup.run(), CANCELLED)


class Refusals(Base):
    def test_checkout_is_refused_unless_named(self):
        os.mkdir(os.path.join(self.root, ".git"))
        self.assertIsNone(engine.root_problem(self.root, True))
        setup = engine.Setup(root=self.root, explicit_root=False, steps=self.fakes.steps, emit=self.events.append)
        self.assertEqual(setup.run(), FAILED)
        self.assertEqual(os.listdir(self.root), [".git"])
        self.assertEqual(self.run_setup(), OK)          # root given: allowed

    def test_one_setup_at_a_time(self):
        os.mkdir(self.work)
        with engine.Lock(self.work):
            self.assertEqual(self.run_setup(), FAILED)
            self.assertIn("already running", self.last()["message"])
            self.assertEqual(self.fakes.calls, [])
        self.assertEqual(self.run_setup(), OK)

    def test_lock_goes_with_a_killed_process(self):
        os.mkdir(self.work)
        code = ("import sys, time; sys.path.insert(0, sys.argv[1]); import engine\n"
                "with engine.Lock(sys.argv[2]):\n    print('held', flush=True); time.sleep(60)")
        holder = subprocess.Popen([sys.executable, "-c", code, os.path.dirname(HERE), self.work],
                                  stdout=subprocess.PIPE, text=True)
        try:
            self.assertEqual(holder.stdout.readline().strip(), "held")
            self.assertEqual(self.run_setup(), FAILED)
        finally:
            holder.kill()
            holder.wait()
            holder.stdout.close()
        end = time.monotonic() + 10         # Windows lets go a moment after the process ends
        while self.run_setup() != OK:
            self.assertLess(time.monotonic(), end, self.last())
            time.sleep(0.2)


class Tidy(Base):
    def test_never_leaves_setup_work(self):
        outside = os.path.join(self.base, "outside")
        keep = self.put("keep.txt", "1", outside)
        ctx = Ctx(self.root, jobs=1)
        junction(os.path.join(ctx.work, "link_at_top"), outside)
        os.makedirs(os.path.join(ctx.work, "build", "deep"))
        junction(os.path.join(ctx.work, "build", "deep", "link_inside"), outside)
        locked = self.put("build/readonly.obj", "1", ctx.work)
        os.chmod(locked, 0o444)
        long = engine._long(os.path.join(ctx.work, "tools", *["a" * 60] * 5))
        os.makedirs(long)
        self.assertEqual(engine.tidy(ctx), [])
        self.assertEqual(os.listdir(ctx.work), ["logs"])
        self.assertEqual(read(keep), "1")

    def test_a_file_in_use_does_not_fail_setup(self):
        ctx = Ctx(self.root, jobs=1)
        with open(self.put("tools/busy", "1", ctx.work)):
            self.assertEqual(engine.tidy(ctx), ["tools"])


class CommandLine(Base):
    def main(self, *args):
        out = io.StringIO()
        code = engine.main(list(args), steps=self.fakes.steps, out=out)
        return code, out.getvalue().splitlines()

    def inputs(self):
        return ["--prepare", f"--game={self.files['pkg']}", f"--rap={self.files['rap']}",
                f"--firmware={self.files['pup']}", f"--root={self.root}", "--jobs=1", "--json"]

    def test_json_lines(self):
        code, lines = self.main(*self.inputs(), "--accept-build-tools-licence")
        self.assertEqual(code, OK)
        events = [json.loads(line) for line in lines]
        self.assertEqual({e["type"] for e in events}, {"message", "progress", "done"})
        self.assertEqual(events[-1]["type"], "done")
        progress = [e for e in events if e["type"] == "progress"]
        self.assertTrue(all({"step", "fraction", "overall", "left"} <= e.keys() for e in progress))

    def test_a_stray_print_stays_off_stdout(self):
        self.fakes.during["translate"] = lambda _: print("noise")
        keep, sys.stderr = sys.stderr, io.StringIO()
        try:
            _, lines = self.main(*self.inputs(), "--accept-build-tools-licence")
        finally:
            sys.stderr = keep
        [json.loads(line) for line in lines]

    def test_json_error(self):
        code, lines = self.main(*self.inputs())
        self.assertEqual(code, BAD_PC)
        self.assertEqual(json.loads(lines[-1])["type"], "error")

    def test_wrong_option(self):
        code, lines = self.main("--json", "--nonsense")
        self.assertEqual(code, FAILED)
        self.assertEqual(json.loads(lines[-1])["type"], "error")

    def test_plain_text(self):
        args = [a for a in self.inputs() if a != "--json"]
        code, lines = self.main(*args, "--accept-build-tools-licence")
        self.assertEqual(code, OK)
        self.assertIn("The game is ready", lines[-1])


class Time(unittest.TestCase):
    def test_text(self):
        self.assertEqual(engine.time_text(20), "Less than a minute left")
        self.assertEqual(engine.time_text(61), "About 2 minutes left")
        self.assertEqual(engine.time_text(3600), "About 1 hour left")
        self.assertEqual(engine.time_text(3900), "About 1 hour 5 minutes left")

    def test_a_slow_pc_gets_a_longer_estimate(self):
        now = [0.0]
        e = engine.Estimate(clock=lambda: now[0])
        e.begin("check")
        e.end()
        before = e.read()[1]
        e.begin("tools")
        now[0] += 2 * engine.MINUTES_TOOLS * 60          # twice as slow as guessed
        e.end()
        self.assertEqual(before, "About 25 minutes left")
        self.assertEqual(e.read()[1], "About 37 minutes left")


class LauncherLines(unittest.TestCase):
    """What RecompLauncher reads from --progress-lines."""

    def lines(self, event, style="lines"):
        import io
        out = io.StringIO()
        engine._printer(style, out)(event)
        return out.getvalue()

    def test_already_built(self):
        self.assertEqual(self.lines({"type": "done", "exe": "x", "already": True}), "progress 1 Already built\n")
        self.assertIn("ready", self.lines({"type": "done", "exe": "x", "already": False}))

    def test_wrong_file_names_its_row(self):
        error = {"type": "error", "message": "Not this one.\nPick another.", "log": None, "input": "firmware"}
        self.assertEqual(self.lines(error), "wrong-input firmware Not this one. Pick another.\n")
        self.assertNotIn("wrong-input", self.lines(error, ""))

    def test_other_errors_stay_plain(self):
        self.assertEqual(self.lines({"type": "error", "message": "Full.", "log": None}), "Full.\n")


if __name__ == "__main__":
    unittest.main()
