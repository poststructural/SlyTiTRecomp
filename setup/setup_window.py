"""The one window the player sees. The work itself is engine.py's, run in a thread."""
import ctypes
import glob
import os
import queue
import subprocess
import sys
import threading
import traceback
import uuid
import webbrowser
from ctypes import wintypes

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)                    # python -I leaves it out

import tkinter as tk
from tkinter import filedialog, font, ttk

import engine
from common import SetupError

TITLE = "Sly Cooper: Thieves in Time - Setup"
SONY_URL = "https://www.playstation.com/en-us/support/hardware/ps3/system-software/"
LICENCE_URL = "https://go.microsoft.com/fwlink/?LinkId=2179911"
SHORTCUT_NAME = "Sly Cooper Thieves in Time.lnk"
DETACHED_PROCESS, NEW_PROCESS_GROUP = 0x00000008, 0x00000200

# key, heading, file dialog name and pattern, where it comes from
ROWS = (("pkg", "1  Your game (.pkg)", "Game package", "*.pkg",
         "The US download of the game (NPUA80875), saved from your own PS3 or PlayStation account."),
        ("rap", "2  Your licence (.rap)", "Licence", "*.rap",
         "The game's licence file, exported from your own PS3. That needs a PS3 with custom firmware."),
        ("pup", "3  PS3 firmware (PS3UPDAT.PUP)", "PS3 firmware", "*.PUP",
         "The PS3 system software from Sony's website, or the PS3UPDAT.PUP you used to update your own PS3."))

GREY, GREEN, RED, BLUE = "#5c5c5c", "#146c2e", "#b3261e", "#0b5cad"


def files_beside(folder):
    """The player's files dropped next to Setup.cmd: only when there is exactly one of a kind."""
    found = {}
    for key, pattern in (("pkg", "*.pkg"), ("rap", "*.rap"), ("pup", "PS3UPDAT.PUP")):
        matches = [p for p in glob.glob(os.path.join(glob.escape(folder), pattern)) if os.path.isfile(p)]
        if len(matches) == 1:
            found[key] = matches[0]
    return found


def play(root):
    subprocess.Popen([os.path.join(root, engine.EXE)], cwd=root, stdin=subprocess.DEVNULL,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True,
                     creationflags=DETACHED_PROCESS | NEW_PROCESS_GROUP)


class _GUID(ctypes.Structure):
    _fields_ = [("raw", ctypes.c_ubyte * 16)]

    def __init__(self, text):
        super().__init__()
        self.raw[:] = uuid.UUID(text).bytes_le


def desktop_folder():
    """The real desktop, also when OneDrive has moved it."""
    path = ctypes.c_wchar_p()
    desktop = _GUID("B4BFCC3A-DB2C-424C-B029-7FE99A87C641")
    if ctypes.windll.shell32.SHGetKnownFolderPath(ctypes.byref(desktop), 0, None, ctypes.byref(path)):
        raise OSError("no desktop folder")
    try:
        return path.value
    finally:
        ctypes.windll.ole32.CoTaskMemFree(path)


def make_shortcut(root, folder=None):
    """A .lnk through the shell's own interface: the script host mangles non-ANSI folder names."""
    target = os.path.join(root, engine.EXE)
    link = os.path.join(folder or desktop_folder(), SHORTCUT_NAME)
    ole = ctypes.OleDLL("ole32")

    def call(obj, index, types, *args):
        table = ctypes.cast(obj, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
        ctypes.WINFUNCTYPE(ctypes.HRESULT, ctypes.c_void_p, *types)(table[index])(obj, *args)

    ctypes.windll.ole32.CoInitialize(None)
    shell, file = ctypes.c_void_p(), ctypes.c_void_p()
    ole.CoCreateInstance(ctypes.byref(_GUID("00021401-0000-0000-C000-000000000046")), None, 1,
                         ctypes.byref(_GUID("000214F9-0000-0000-C000-000000000046")), ctypes.byref(shell))
    try:
        call(shell, 20, [wintypes.LPCWSTR], target)                                 # SetPath
        call(shell, 9, [wintypes.LPCWSTR], root)                                    # SetWorkingDirectory
        call(shell, 0, [ctypes.c_void_p, ctypes.c_void_p],                          # QueryInterface
             ctypes.byref(_GUID("0000010B-0000-0000-C000-000000000046")), ctypes.byref(file))
        call(file, 6, [wintypes.LPCWSTR, wintypes.BOOL], link, True)                # IPersistFile.Save
    finally:
        for obj in (file, shell):
            if obj:
                table = ctypes.cast(obj, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
                ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)(table[2])(obj)  # Release
    return link


class App:
    def __init__(self, window, root_dir=None, steps=None, beside=None):
        self.window = window
        self.explicit = root_dir is not None
        self.root_dir = os.path.abspath(root_dir or engine.default_root())
        self.beside = beside or engine.default_root()
        self.steps = steps
        self.events = queue.Queue()
        self.setup = self.thread = None
        self.closing = self.again = self.running = self.failed = False
        self.note, self.detail = ("", GREY), ""
        self.log_path = None
        self.token = {key: 0 for key, *_ in ROWS}
        self.good = {key: False for key, *_ in ROWS}
        self.paths = {key: tk.StringVar(window) for key, *_ in ROWS}
        self.checked = {key: None for key, *_ in ROWS}
        self.accepted = tk.BooleanVar(window, False)
        self.scale = window.winfo_fpixels("1i") / 96
        self.problem = engine.root_problem(self.root_dir, self.explicit)
        if self.steps is None and not self.problem:
            try:
                self.steps = engine.load_steps()
            except Exception:
                traceback.print_exc()
                self.problem = "Some of setup's files are missing. Extract the whole zip again."

        window.title(TITLE)
        window.resizable(False, False)
        window.protocol("WM_DELETE_WINDOW", self.close)
        self._style()
        self.main = ttk.Frame(window, padding=self.px(20, 14, 20, 16))
        self.main.grid(sticky="nsew")
        self.main.columnconfigure(0, weight=1, minsize=self.px(620))
        ttk.Label(self.main, text="Sly Cooper: Thieves in Time", style="Title.TLabel").grid(sticky="w")
        self.subtitle = ttk.Label(self.main, style="Grey.TLabel")
        self.subtitle.grid(sticky="w", pady=self.px(0, 8))
        self._build_setup_page()
        self._build_ready_page()

        self.installed = not self.problem and engine.is_installed(self.root_dir)
        folder_check = getattr(getattr(self.steps, "checks", None), "check_folder", None)
        if folder_check and not self.installed:     # OneDrive and the like: say it before any picking
            try:
                folder_check(self.root_dir)
            except SetupError as error:
                self.problem = error.message
        if self.installed:
            self.show_ready("The game is ready.")
        else:
            self.show_setup()
        self._poll()

    # looks ----------------------------------------------------------------
    def px(self, *values):
        scaled = tuple(round(v * self.scale) for v in values)
        return scaled[0] if len(scaled) == 1 else scaled

    def _style(self):
        for name in ("TkDefaultFont", "TkTextFont"):
            font.nametofont(name).configure(family="Segoe UI", size=10)
        style = ttk.Style(self.window)
        if "vista" in style.theme_names():
            style.theme_use("vista")
        style.configure("Title.TLabel", font=("Segoe UI Semibold", 16))
        style.configure("Head.TLabel", font=("Segoe UI Semibold", 10))
        style.configure("Big.TLabel", font=("Segoe UI Semibold", 12))
        style.configure("Grey.TLabel", foreground=GREY)
        style.configure("TButton", padding=self.px(8, 2))
        style.configure("Main.TButton", padding=self.px(22, 6))
        style.configure("Horizontal.TProgressbar", thickness=self.px(14))
        # Enter presses the button that has the focus, as everywhere else in Windows.
        self.window.bind_class("TButton", "<Return>", lambda e: e.widget.invoke())
        self.window.bind_class("TCheckbutton", "<Return>", lambda e: e.widget.invoke())

    def _wrapped(self, parent, width, **options):
        return ttk.Label(parent, wraplength=self.px(width), justify="left", **options)

    def _link(self, parent, text, action):
        plain, under = ("Segoe UI", 10), ("Segoe UI", 10, "underline")
        link = tk.Label(parent, text=text, fg=BLUE, cursor="hand2", takefocus=1, font=under,
                        bg=ttk.Style(self.window).lookup("TFrame", "background"),
                        highlightthickness=1, borderwidth=0)
        link.configure(highlightbackground=link["bg"], highlightcolor=BLUE)
        for event in ("<Button-1>", "<Return>", "<space>"):
            link.bind(event, lambda _e: action())
        return link

    # pages ----------------------------------------------------------------
    def _build_setup_page(self):
        page = self.setup_page = ttk.Frame(self.main)
        page.columnconfigure(0, weight=1)
        self.inputs = []
        self.status, self.browse = {}, {}
        for key, heading, kind, pattern, hint in ROWS:
            block = ttk.Frame(page)
            block.grid(sticky="ew", pady=self.px(0, 8))
            block.columnconfigure(0, weight=1)
            top = ttk.Frame(block)
            top.grid(row=0, column=0, columnspan=3, sticky="ew")
            top.columnconfigure(1, weight=1)
            ttk.Label(top, text=heading, style="Head.TLabel").grid(row=0, column=0, sticky="nw")
            status = self.status[key] = self._wrapped(top, 380)
            status.configure(justify="right")
            status.grid(row=0, column=1, sticky="e")
            entry = ttk.Entry(block, textvariable=self.paths[key])
            entry.grid(row=1, column=0, sticky="ew", pady=self.px(2, 2))
            # A long path shows its end, where the file's name is.
            self.paths[key].trace_add("write", lambda *_, e=entry: e.after_idle(e.xview_moveto, 1))
            entry.bind("<Map>", lambda _e, e=entry: e.after_idle(e.xview_moveto, 1))
            entry.bind("<FocusOut>", lambda _e, k=key: self.check_file(k))
            entry.bind("<Return>", lambda _e, k=key: self.check_file(k))
            browse = self.browse[key] = ttk.Button(block, text="Browse...",
                                                   command=lambda k=key, n=kind, p=pattern: self.pick(k, n, p))
            browse.grid(row=1, column=1, padx=self.px(8, 0))
            self.inputs += [entry, browse]
            if key == "pup":
                sony = ttk.Button(block, text="Get it from Sony", command=lambda: webbrowser.open(SONY_URL))
                sony.grid(row=1, column=2, padx=self.px(8, 0))
                self.inputs.append(sony)
            self._wrapped(block, 610, text=hint, style="Grey.TLabel").grid(row=2, column=0, columnspan=3, sticky="w")

        ttk.Separator(page).grid(sticky="ew", pady=self.px(2, 8))
        licence = ttk.Frame(page)
        licence.grid(sticky="w")
        box = ttk.Checkbutton(licence, text="I accept Microsoft's licence for the C++ build tools",
                              variable=self.accepted, command=self.refresh)
        box.grid(row=0, column=0)
        self._link(licence, "Read the licence", lambda: webbrowser.open(LICENCE_URL)).grid(
            row=0, column=1, padx=self.px(10, 0))
        self.inputs.append(box)
        self._wrapped(page, 610, style="Grey.TLabel",
                      text="Setup downloads about 1.4 GB of build tools. It also downloads the PS3 emulator RPCS3 "
                           "for a short time, to decrypt your files. You need about 35 GB of free space.").grid(
            sticky="w", pady=self.px(4, 0))
        ttk.Separator(page).grid(sticky="ew", pady=self.px(10, 10))

        action = ttk.Frame(page)
        action.grid(sticky="ew")
        action.columnconfigure(0, weight=1)
        self.step_text = self._wrapped(action, 440, style="Head.TLabel")
        self.step_text.grid(row=0, column=0, sticky="w")
        self.bar = ttk.Progressbar(action, maximum=1000)
        self.bar.grid(row=1, column=0, columnspan=3, sticky="ew", pady=self.px(6, 4))
        self.message = self._wrapped(action, 370)
        self.message.grid(row=2, column=0, sticky="nw")
        buttons = ttk.Frame(action)
        buttons.grid(row=2, column=1, columnspan=2, sticky="se", padx=self.px(10, 0))
        self.log_button = ttk.Button(buttons, text="Open log", command=self.open_log)
        self.back_button = ttk.Button(buttons, text="Back", command=lambda: self.show_ready("The game is ready."))
        self.cancel_button = ttk.Button(buttons, text="Cancel", style="Main.TButton", command=self.cancel)
        self.install_button = ttk.Button(buttons, text="Install", style="Main.TButton", command=self.install)
        for column, button in enumerate((self.log_button, self.back_button, self.cancel_button, self.install_button)):
            button.grid(row=0, column=column, padx=self.px(8, 0))

    def _build_ready_page(self):
        page = self.ready_page = ttk.Frame(self.main)
        page.columnconfigure(0, weight=1)
        ttk.Separator(page).grid(sticky="ew", pady=self.px(0, 14))
        self.ready_text = ttk.Label(page, style="Big.TLabel")
        self.ready_text.grid(sticky="w")
        self.ready_note = self._wrapped(page, 610, style="Grey.TLabel")
        self.ready_note.grid(sticky="w", pady=self.px(4, 14))
        buttons = ttk.Frame(page)
        buttons.grid(sticky="ew")
        buttons.columnconfigure(2, weight=1)
        self.again_button = ttk.Button(buttons, text="Set up again", command=lambda: self.show_setup(again=True))
        self.again_button.grid(row=0, column=0)
        self.shortcut_button = ttk.Button(buttons, text="Make a desktop shortcut", command=self.shortcut)
        self.shortcut_button.grid(row=0, column=1, padx=self.px(8, 0))
        self.play_button = ttk.Button(buttons, text="Play", style="Main.TButton", command=self.play)
        self.play_button.grid(row=0, column=3, sticky="e")

    def show_ready(self, text):
        self.installed, self.again = True, False
        self.setup_page.grid_remove()
        self.ready_page.grid(sticky="ew")
        self.subtitle.configure(text="Installed on this PC.")
        self.ready_text.configure(text=text)
        self.ready_note.configure(text="Press Play to start. Next time, open Setup.cmd again or use a desktop shortcut.")
        self.play_button.focus_set()

    def show_setup(self, again=False):
        self.again = again
        self.ready_page.grid_remove()
        self.setup_page.grid(sticky="ew")
        update = not again and not self.problem and engine.is_update(self.root_dir)
        self.subtitle.configure(text="A new version. Press Install to build it; your saves and settings stay." if update
                                else "Builds the game on your PC from your own three files.")
        saved = {} if self.problem else {**files_beside(self.beside), **engine.remembered(self.root_dir)}
        self.need_files = not self.problem and (again or engine.needs_files(self.root_dir))
        for key, *_ in ROWS:
            if not self.paths[key].get():
                self.paths[key].set(saved.get(key, ""))
            self.checked[key] = None
            self.check_file(key)
        self.idle()
        self.browse["pkg"].focus_set() if self.need_files else self.install_button.focus_set()

    # the action area ------------------------------------------------------
    def _action(self, step="", message="", color=GREY, bar=False, buttons=()):
        self.step_text.configure(text=step)
        self.step_text.grid() if step else self.step_text.grid_remove()
        self.bar.grid() if bar else self.bar.grid_remove()
        self.message.configure(text=message, foreground=color)
        for button in (self.log_button, self.back_button, self.cancel_button, self.install_button):
            button.grid() if button in buttons else button.grid_remove()

    def idle(self, note="", color=GREY):
        self.running = False
        for widget in self.inputs:
            widget.state(["!disabled"])
        self.install_button.configure(text="Set up again" if self.again else "Install")
        self.note = (note, color)
        self.failed = False
        buttons = [self.install_button] + ([self.back_button] if self.again else [])
        self._action(message=note, color=color, buttons=buttons)
        self.refresh()

    def refresh(self):
        """Install is on only when it can work."""
        if self.running:
            return
        missing = []
        if self.need_files and not all(self.good.values()):
            missing.append("pick your three files")
        if not self.accepted.get():
            missing.append("tick the licence box")
        ready = not self.problem and not missing
        self.install_button.state(["!disabled"] if ready else ["disabled"])
        if self.problem:
            self.message.configure(text=self.problem, foreground=RED)
        elif not self.failed and not self.note[0]:
            text = " and ".join(missing)
            self.message.configure(text=f"To go on, {text}." if missing else "Ready to install.", foreground=GREY)

    # the player's files ---------------------------------------------------
    def pick(self, key, kind, pattern):
        current = self.paths[key].get()
        start = os.path.dirname(current) if current else self.beside
        path = filedialog.askopenfilename(parent=self.window, initialdir=start,
                                          title=f"Choose your file: {kind.lower()}",
                                          filetypes=[(kind, pattern), ("All files", "*.*")])
        if path:
            self.paths[key].set(os.path.normpath(path))
            self.checked[key] = None
            self.check_file(key)

    def _status(self, key, text, color):
        self.status[key].configure(text=text, foreground=color)

    def check_file(self, key):
        path = self.paths[key].get().strip().strip('"')
        if not self.need_files:
            self._status(key, "Not needed again", GREY)
            return
        if path == self.checked[key]:
            return
        self.checked[key] = path
        self.token[key] += 1
        self.good[key] = False
        if not path:
            self._status(key, "Not chosen yet", GREY)
        elif not os.path.isfile(path):
            self._status(key, "No file is there. Press Browse.", RED)
        else:
            self._status(key, "Checking...", GREY)
            threading.Thread(target=self._check, args=(key, path, self.token[key]), daemon=True).start()
        self.refresh()

    def _check(self, key, path, token):
        try:
            text, good = str(getattr(self.steps.checks, "check_" + key)(path)), True
        except SetupError as e:
            text, good = e.message, False
        except Exception:
            traceback.print_exc()
            text, good = "This file could not be read. Copy it again, or pick another.", False
        self.events.put(("checked", key, token, text, good))

    # setup ----------------------------------------------------------------
    def install(self):
        if self.running or self.install_button.instate(["disabled"]):
            return
        paths = {k: (self.paths[k].get().strip().strip('"') or None) if self.need_files else None for k in self.paths}
        self.setup = engine.Setup(root=self.root_dir, explicit_root=self.explicit, steps=self.steps,
                                  emit=lambda event: self.events.put(("engine", event)),
                                  accept_licence=self.accepted.get(), again=self.again, **paths)
        self.running, self.failed, self.log_path = True, False, None
        for widget in self.inputs:
            widget.state(["disabled"])
        self.bar.configure(value=0)
        self.detail = ""
        self._action(step="Starting...", bar=True, buttons=[self.cancel_button])
        self.cancel_button.state(["!disabled"])
        self.cancel_button.focus_set()
        self.thread = threading.Thread(target=self.setup.run, daemon=True)
        self.thread.start()

    def cancel(self):
        if self.setup:
            self.setup.cancel()
            self.cancel_button.state(["disabled"])
            self.step_text.configure(text="Stopping...")

    def _engine(self, event):
        kind = event["type"]
        stopping = self.cancel_button.instate(["disabled"])
        if kind == "message":
            self.detail = event["text"]
        elif kind == "progress" and not stopping:
            self.step_text.configure(text=f"Step {event['number']} of {event['of']}: {event['label']}")
            self.detail = event["text"] or self.detail
        elif kind == "done":
            self.running = False
            self.show_ready("Done. The game is ready.")
        elif kind == "error":
            self._failed(event)

    def _failed(self, event):
        if event["code"] == engine.CANCELLED:
            self.idle("Stopped. Press Install to carry on where it left off.")
        else:
            self.idle()
            self.failed, self.log_path = True, event["log"]
            buttons = [self.install_button] + ([self.back_button] if self.again else [])
            if self.log_path:
                buttons.append(self.log_button)
            self._action(message=event["message"], color=RED, buttons=buttons)
            self.install_button.focus_set()

    def _poll(self):
        while True:
            try:
                what, *rest = self.events.get_nowait()
            except queue.Empty:
                break
            if what == "checked":
                key, token, text, good = rest
                if token == self.token[key] and self.need_files:
                    self.good[key] = good
                    self._status(key, ("\u2714  " if good else "\u2716  ") + text, GREEN if good else RED)
                    self.refresh()
            else:
                self._engine(rest[0])
        if self.setup and self.running:
            overall, left = self.setup.estimate()
            self.bar.configure(value=overall * 1000)
            line = f"{overall:.0%} done. {left}."
            self.message.configure(text=f"{line}\n{self.detail}" if self.detail else line, foreground=GREY)
        if self.closing and not (self.thread and self.thread.is_alive()):
            self.window.destroy()
            return
        self.window.after(100, self._poll)

    # after ----------------------------------------------------------------
    def play(self):
        try:
            play(self.root_dir)
        except OSError:
            traceback.print_exc()
            self.ready_note.configure(text="The game did not start. Press Set up again. If Windows or your "
                                           "antivirus blocked it, allow Sly4Recomp.exe first.")
            return
        self.window.destroy()

    def shortcut(self):
        try:
            make_shortcut(self.root_dir)
            text = "A shortcut is now on your desktop."
        except OSError:
            traceback.print_exc()
            text = "The shortcut could not be made. You can start the game from this window."
        self.ready_note.configure(text=text)

    def open_log(self):
        if self.log_path:
            subprocess.Popen(["notepad.exe", self.log_path])

    def close(self):
        # The window goes once the engine has stopped its programs.
        self.closing = True
        if self.thread and self.thread.is_alive():
            self.cancel()
            self.step_text.configure(text="Stopping, then closing...")


def make_window():
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except (AttributeError, OSError):
        pass
    return tk.Tk()


def main():
    import argparse
    p = argparse.ArgumentParser()
    p.add_argument("--root", help="where to install (default: the folder above setup)")
    args = p.parse_args()
    for name in ("stdout", "stderr"):           # pythonw has neither
        if getattr(sys, name) is None:
            setattr(sys, name, open(os.devnull, "w"))
    try:
        window = make_window()
        root_dir = os.path.abspath(args.root or engine.default_root())
        logs = os.path.join(root_dir, "setup-work", "logs")
        if not engine.root_problem(root_dir, args.root is not None):
            os.makedirs(logs, exist_ok=True)
            sys.stderr = open(os.path.join(logs, "window.log"), "a", encoding="utf-8", buffering=1)
        App(window, args.root)
        window.mainloop()
    except Exception:
        traceback.print_exc()
        ctypes.windll.user32.MessageBoxW(
            None, "Setup could not open its window. Extract the whole zip into a folder of your own, "
                  "like Documents, and start Setup.cmd again.", TITLE, 0x10)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
