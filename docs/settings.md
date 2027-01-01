# Settings

The port keeps its settings in `settings.ini`, a plain text file (UTF-8 without a BOM) beside the folder `saves`. The game's
menu writes the same file (Options, PC). It is made at the first start, with every setting in it.

| Section | Key | Values | Default | In the menu | Takes effect |
|---|---|---|---|---|---|
| Display | fps | 30, 60 | 30 | Frame Rate | at once |
| Display | mode | windowed, borderless (fullscreen counts as borderless) | windowed | Window Mode | at once, asks "Keep these settings?" |
| Display | monitor | 0 (main), 1, 2 … | 0 | Monitor | at once, asks |
| Display | window_size | width x height, as 1280x720 | 1280x720 | Window Size | at once, asks; only for windowed |
| Display | vsync | true, false | true | V-Sync | at once |
| Display | fps_counter | true, false | false | FPS Counter | at once |
| Graphics | resolution_scale | 1, 2, 3 | 1 | Internal Resolution | at once, asks |
| Graphics | antialiasing | auto, smaa, fxaa, off | auto | Edge Smoothing | at once: auto is the game's own at resolution 1, and smaa above that |
| Graphics | soft_shadows | true, false | true | Soft Shadows | from the next start |
| General | skip_logos | true, false | false | Skip Logos | from the next start; the health warning stays |
| General | background | run, mute, pause | run | In Background | at once: what the game does while another program is in front |
| Archipelago | mode | off, all, mine, tracker | off | Archipelago | at once; the pause menu's item from the next start ([archipelago.md](archipelago.md)) |
| General | console | true, false | false | not in the menu | from the next start: a window that follows the log |

| Controller | deadzone | 0 to 40 (percent) | 8 | Controls, Stick Dead Zone | at once |
| Controller | motion | auto, stick, off | auto | Controls, Motion Control | at once: auto is the controller's sensor and the right stick |
| Controller | pad.<action> | button names, `|` between several | the PS3's own | Controls | at once |
| Keyboard | key.<action> | key names, `|` between several | see PLAY.md | Controls | at once |

**Actions:** cross, circle, square, triangle, l1, r1, l2, r2, l3, r3, start, select, up, down, left, right (the D-pad), left_stick_up, _down, _left, _right,
right_stick_up, _down, _left, _right, and for the keyboard walk. An action has at most 4 keys. Nothing after `=` means no key, except for cross, circle and start.

**Keys:** letters, digits, F1 to F12 without F9, Space, Return, Escape, Tab, Backspace, Shift, Ctrl, Alt, Up, Down, Left, Right, Mouse Left, Mouse Right, Mouse Middle,
Mouse 4, Mouse 5, Wheel Up, Wheel Down, and Insert, Delete, Home, End, Page Up, Page Down, Caps Lock, Num 0 to Num 9, Comma, Period, Slash and the like.
**Buttons:** Cross, Circle, Square, Triangle (or A, B, X, Y), L1 to R3 (or LB, RB, LT, RT, LS, RS), Start, Select, Up, Down, Left, Right, PS, Touchpad, Share,
Left Stick Up and so on. More in `docs/input.md`.

- Section names match in any case, keys only as written. `;` or `#` begins a comment, also after a value.
- A missing or impossible value counts as its default and is named in the log. Comments and lines the game does not know stay.
- A file that is not text is kept as `settings.ini.damaged`, and a new one is written.
- A change in the menu is written at once, after reading the file again, so what another program changed meanwhile stays.

**Which value counts:** command line, then environment variable, then the file, then the default. A value from the first two
is for that start only: it is not written to the file, and the menu shows it greyed out with the reason.

| Setting | Variable |
|---|---|
| fps, mode, window_size | SLY4_FPS, RSX_DISPLAY, RSX_WINDOW |
| vsync, resolution_scale | RSX_VSYNC (0 or 1), RSX_SCALE |
| monitor, soft_shadows, fps_counter | SLY4_MONITOR, SLY4_SOFT_SHADOWS, SLY4_FPS_COUNTER |
| antialiasing | SLY4_ANTIALIASING (the engine's own variable RSX_SMOOTH = title, smaa, fxaa or off goes before it) |
| deadzone, motion | PAD_DEADZONE, SLY4_MOTION |
| skip_logos, background, console | SLY4_SKIP_LOGOS, SLY4_BACKGROUND, SLY4_CONSOLE |

## Starting the game

`Sly4Recomp.exe` starts by itself, from any current folder. Options:

    --game <EBOOT.elf, or a folder with the game in it>
    --data <folder>          settings.ini, saves and logs
    --saves <folder>         the saves alone (savedata and hdd1 in it)
    --settings <file>
    --set Section/key=value  one setting, for this start

- The data folder is `--data`, else the variable `RECOMPLAUNCHER_DATA`, else the port's own folder: the exe's folder
  with `saves` or `game` in it, or the nearest one above with `saves` or `work\game`.
- Saves already in the port's own folder stay in use when the data folder has none. They are never moved.
- The game is looked for in the data folder, then in the port's folder: `game\PS3_GAME\USRDIR`, `work\game\PS3_GAME\USRDIR`
  or `PS3_GAME\USRDIR`. If it is not there a message says where it was looked for.
- The log goes to `logs` in the data folder: a new file for each start, the newest 10 are kept. That is so for a double-click and for
  RecompLauncher (`RECOMPLAUNCHER` or `RECOMPLAUNCHER_DATA` is set), which gets a copy as well. If the output is redirected any other way, as the play files do, that file is the log.
- Compiled shaders go to `shader_cache` in the data folder, so that the next start has them ready. The folder is filled as you play, made again
  for each new build of the program, and can be deleted at any time. `SLY4_SHADER_CACHE=0` leaves it out; `PS3RECOMP_DXBC_CACHE=<folder>` names another one.
- Lines with `[pad]` or `[cellPad]` say which controller connected, whether it has a motion sensor, and the first press of each button and first move of each stick and of the sensor.
- No console window opens. A start that fails and a crash show a message box that names the log (not with `SLY4_NO_BOX=1`).
- The data folder may be written in any way (letter case, slashes, relative, a slash at the end): it is the port's own folder if it is the same one.
- Exit code 0 after a normal end, 2 when it could not start.

Code: `port/settings.cpp` (the file), `port/startup.cpp` (the start), `port/menus.cpp` (the menu). Test: `port\tests\build_settings_test.bat`.
The shader folder: `port/shader_cache.cpp`, `port\tests\build_shader_cache_test.bat`.
