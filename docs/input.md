# Keys, buttons and the motion sensor

Files: `port/bindings.*` (which key or button does what, and its part of settings.ini), `port/keys.*` (reads keys and mouse), `port/motion.*`
(tilt and shake), `port/menus.cpp` (Options, PC, Controls), `ps3recomp/libs/input/cellPad.c` (controllers, dead zone).
Tests: `port\tests\build_keys_test.bat` makes `keys_test.exe` and `motion_test.exe`.

## Keys and buttons
- Letters, digits and signs are bound by their place on the keyboard, named as on a US one. Names are RecompLauncher's (`Space`, `Mouse Left`, `Wheel Up` …),
  with some more of our own (`Num 4`, `Comma`, `Home` …). Up to 4 per action. F9 can't be bound: it marks a place in the log.
- **Menus always work:** while a menu, a question or "Job Failed!" is up, the arrow keys, Return and Escape do their usual thing whatever is bound, and so do a
  controller's D-pad, Cross, Circle and Start. Which screens count is in `where()` in port/menus.cpp. In play only the bound keys count.
- Cross, Circle and Start can't be left with nothing: the last key or button of these can only be changed, and a file without one gets the default back.
- Walk is a push of 90 of 127. The game moves nobody at half a push: 0 m/s at 0.50, 1.6 at 0.55, 2.9 at 0.71, 6.1 at full (measured from Sly's body, run 395).
  It was 64 until 2026-12-27, so holding Ctrl stopped Sly.

## Motion sensor
The game takes the sensor's samples from one function, 0x464288, in these scenes, and from 0x3D360C for a shake. Both are in `port/hooks.txt`.

| Called from | Scene | Reads | Tried in the game |
|---|---|---|---|
| 0x3E7664 | Spark Runner (hacking game with a ball) | tilt, both ways | to the goal at 60 with the stick and at 30 with a sensor's values |
| 0x3FC334 | balancing | tilt left and right | won, 25 of 25 (IceAge_GettingStronger, "Slippery Slope") |
| 0x3B6954, 0x3B7194 | fishing | tilt, both ways | the hook goes where it should, stick and keys (Japan_Fishy) |
| 0x3D360C | the Arabian dance: "Shake" | a shake | counts with the stick, the keys and a sensor's values |
| 0x1E76D0, 0x1E9600 | safes | tilt, averaged over 0.25 s; without motion the same code reads a stick | opened fully with the stick; a sensor not tried |

- The sensor of a PS4 or PS5 controller is used when there is one, and the right stick (or its keys) as well: full is 45 degrees, a quick flick is a shake.
  Outside these scenes the game gets a controller lying flat, so the camera and nothing else moves with the stick.
- The controller's angle at a scene's start counts as level, up to 20 degrees sideways and 52 to the front, so nobody has to hold it flat.
- Axes and scale: `motion_test.exe`. **A real controller's sensor has not been tried yet.**
- **A one-minute test with a real PS4 or PS5 controller** (`Controller test of the new build.cmd`, part 2: straight into the fishing with a copy of the save):
  hold the controller as usual when the fish appear. 1. Tilt it left, then right: the hook should go the same way. 2. Tilt it towards you and away: down and up.
  3. Hold it still: the hook should come to rest in the middle and not drift. 4. Put it flat on the table for ten seconds: still no drift. 5. Push the right stick: works too.
- To test without one: `SLY4_FAKE_PAD=<file>` with `rs:x,y` or `accel:x,y,z`, `SLY4_FAKE_KEYS=<file>`, `SLY4_MOTION_LOG=1`.

## Showing the bound key in the game's prompts (not built)
The prompts are icons in the game's text: `$BUTTON_X` and the like, drawn from the font's icon pictures. The names are swapped where a text is made ready,
so a port could put the bound key's name there as text, as the Controls page does. Pictures of keys, or of an Xbox controller's buttons, would be new
drawings in the icon font. Prompts on 3D things in the world (the controller that tilts, "Shake") are models and would stay.
