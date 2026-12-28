import os
import shutil
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE), HERE]

import setup_window
from fake_steps import Fakes


class Window(unittest.TestCase):
    """The window is never shown: it stays withdrawn."""

    def setUp(self):
        self.root = tempfile.mkdtemp(prefix="it's (a) & füll ")
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        self.tk = setup_window.tk.Tk()
        self.tk.withdraw()
        self.addCleanup(self.tk.destroy)
        self.fakes = Fakes()

    def app(self):
        return setup_window.App(self.tk, self.root, steps=self.fakes.steps, beside=self.root)

    def put(self, name, text="good"):
        path = os.path.join(self.root, name)
        with open(path, "w") as f:
            f.write(text)
        return path

    def pump(self, until):
        end = time.monotonic() + 10
        while not until():
            self.tk.update()
            time.sleep(0.02)
            self.assertLess(time.monotonic(), end)

    def accept(self, app):
        app.accepted.set(True)           # a click does both
        app.refresh()

    def on(self, app):
        return not app.install_button.instate(["disabled"])

    def test_install_needs_files_and_licence(self):
        app = self.app()
        app.accepted.set(True)
        app.refresh()
        self.assertFalse(self.on(app))
        for key, name in (("pkg", "g.pkg"), ("rap", "g.rap"), ("pup", "PS3UPDAT.PUP")):
            app.paths[key].set(self.put(name))
            app.check_file(key)
        self.pump(lambda: self.on(app))
        app.accepted.set(False)
        app.refresh()
        self.assertFalse(self.on(app))

    def test_files_beside_are_filled_in_and_wrong_one_is_told(self):
        self.put("g.pkg", "bad")
        self.put("g.rap")
        self.put("PS3UPDAT.PUP")
        app = self.app()
        self.assertTrue(app.paths["pkg"].get().endswith("g.pkg"))
        self.pump(lambda: "region" in app.status["pkg"].cget("text"))
        app.accepted.set(True)
        app.refresh()
        self.assertFalse(self.on(app))

    def test_two_of_a_kind_are_not_guessed(self):
        self.put("a.pkg")
        self.put("b.pkg")
        self.put("c.rap")
        self.assertEqual(list(setup_window.files_beside(self.root)), ["rap"])

    def test_install_to_ready(self):
        for name in ("g.pkg", "g.rap", "PS3UPDAT.PUP"):
            self.put(name)
        app = self.app()
        self.accept(app)
        self.pump(lambda: self.on(app))
        app.install()
        self.pump(lambda: app.installed)
        self.assertIn("ready", app.ready_text.cget("text"))
        app.show_setup(again=True)
        self.assertEqual(app.install_button.cget("text"), "Set up again")

    def test_error_offers_the_log(self):
        for name in ("g.pkg", "g.rap", "PS3UPDAT.PUP"):
            self.put(name)

        def broken(_ctx):
            raise ValueError("boom")

        self.fakes.during["build"] = broken
        app = self.app()
        self.accept(app)
        self.pump(lambda: self.on(app))
        app.install()
        self.pump(lambda: app.failed)
        self.assertTrue(app.log_path)
        self.assertTrue(app.log_button.grid_info())
        self.assertIn("Start setup again", app.message.cget("text"))

    def test_shortcut_in_a_folder_of_choice(self):
        self.put("Sly4Recomp.exe")
        link = setup_window.make_shortcut(self.root, self.root)
        with open(link, "rb") as f:
            self.assertEqual(f.read(4), b"L\0\0\0")


if __name__ == "__main__":
    unittest.main()
