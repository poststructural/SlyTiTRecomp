# 60 fps

`Play Sly 4 at 60 fps.cmd` (SLY4_FPS=60) plays at up to 60; `Play Sly 4.cmd` keeps 30, the default. "Read" means read in the
game's code, "measured" means seen in a run.

## How the game paces itself (read, and measured in runs 006 to 010)

- **The step is variable, in whole vblanks.** 0x53C7E4 sets [0x10C5A64] = (vblanks now - vblanks at the last frame) / 59.94
  (the rate is [0x10C5A34]). At 60 fps it is 1/59.94 s, at 30 fps 2/59.94 s.
- **The game clock** is the object at 0x11DE094, updated once a frame by 0x5DB73C: frame number at +0, step at +4 ([0x11DE098]),
  rate at +0xC, total time at +0x10. The step is held between 0 and 4/59.94 s, so below 15 fps the game slows down.
- **Frame interval** [0x10F0E68]: 0 means "as fast as the vblanks allow" (60 fps), 2 means 30. The loop at 0x53C770 waits for it.
- **The game can ask for 30, but was never seen to.** 0x491AA8 to 0x491B98 set it every frame: 0 first; 2 while an object of type
  0x1A is active and carries flag 0x8000 (0x2A6044); 2 while the byte 0x10C5A42 is up (read all over the renderer; probably stereo 3D,
  inferred) or 0x10B7A0C with a second test. Logged live (work/tmp/asklog.py, asksaves.sh): always 0 in the first 4.5 minutes of a new
  game (opening film included), Murray's street and dock, the hacking game, the warehouse with the rat scene, the film before Japan, the
  hideout and the village. So scenes run at 60 too with this setting, and the uneven switching came from missed deadlines, not from the
  game asking. An earlier version of this file said scenes ask for 30: that was read from this code, not measured. If something does
  ask, the game's own loop at 0x53C770 gives it 30: the 60 setting does not touch the value. Not seen happen.
- **The Binocucom does ask** (2027-01-02, Austin saw it): it is the object of type 0x1A, and the interval is 2 from the moment it opens until it closes, 30.0 fps
  with 3.6 threads busy. Since port/binocucom_rate.cpp it runs at 60. Turning there goes by the clock (91 deg in 1.5 s at 30 and at 60); the zoom was 0.95 or
  1.05 times the angle of view each frame (0x10D258, the rate at 0x1035998), so twice as fast at 60: the rate goes by the step now. SLY4_BINOCUCOM_30=1 leaves the 30.
- SLY4_FRAME_VBLANKS overrides the least vblanks a frame lasts (1 or 2) for tests.

## What made frames late, and what was done

The game starts a frame only once the last flip was taken at a vblank, so its logic, drawing, SPU jobs and smoothing run one after
the other in 16.7 ms, and 0.1 ms too late cost a whole vblank.

| Change | Murray's street at 60 |
|---|---|
| before (run 027) | 35 to 37 fps |
| lifted SPU programs and the runtime built for AVX2 (run 028; port/CMakeLists.txt, build.bat) | 57.3 fps, 4.7% of frames took two vblanks |
| waits of 300 us last 50 us (SLY4_POLL_US; 39 places, none counts them: work/tmp/polls.py) | 56.5 fps, 6.2% (against 55.3 and 8.3% with 300) |
| a flip that missed its vblank is taken at once (GCM_FLIP_LABEL_LATE, d5ff9fd and 9a04c94; run 035) | 59.6 fps, 0.5% |

The exe needs a CPU with AVX2 since then (about 2013 or later).

| the 19 job programs' own functions compiled whole (5bb7ee4; "SPU regions", docs/spu-programs.md; run 076) | 59.9 fps, 0.1% |

All places at 60 on that build, nothing else sampling the game (30 s each unless noted):

| Place | fps | frames in one vblank | median / 99th / mean of worst 1% / longest, ms |
|---|---|---|---|
| Warehouse, seven rats close up (run 074, 50 s; 39 to 43 fps and 56 to 62% before the regions) | 59.7 | 99.8% | 16.8 / 19.5 / 29.1 / 94.5 |
| Murray's street (076) | 59.9 | 99.9% | 16.9 / 21.9 / 25.9 / 32.0 |
| Loading dock, fighting (079) | 59.9 | 100% | 16.5 / 19.5 / 21.2 / 25.4 |
| Metro (077) | 59.9 | 100% | 16.9 / 19.4 / 19.8 / 20.5 |
| Hideout, Japan (078) | 59.9 | 99.9% | 16.9 / 19.8 / 21.9 / 32.6 |
| Japan's village (083, 40 s, walking part of it) | 59.7 | 99.7% | 16.9 / 21.7 / 29.3 / 61.1 |
| Museum hall, roof (before the regions) | 59.9 | 100%, 99.9% | |

## Time of each part per frame at 60

PS3_FTRACE over about 5 s (runs 080 and 081, work/tmp/trace.sh and budget.py), ms: median / 99th percentile / mean of the worst 1%.
The trace itself costs time, so the high figures are upper bounds. The parts overlap; they do not add up to a frame.

| Part | Rat fight | Murray's street |
|---|---|---|
| Whole frame | 16.6 / 17.6 / 18.0 | 16.8 / 24.1 / 28.2 |
| Main thread, working | 4.1 / 5.2 / 5.4 | 4.4 / 5.5 / 6.0 |
| Render thread, working | 1.2 / 1.6 / 1.6 | 1.5 / 2.0 / 2.1 |
| RSX commands, working | 3.8 / 8.0 / 8.4 | 5.7 / 20.0 / 24.4 |
| RSX commands, waiting for the game | 2.4 / 4.0 / 4.3 | 1.4 / 3.2 / 3.4 |
| SPU game code, five SPUs together (sampled, mean only) | 20.7 | 27.9 |
| GPU (its own timestamps, mean only) | 0.7 | 0.9 to 1.7 |
| Smoothing's picture out / back in (measured before the regions) | | about 2 / 0.6 |

The slowest frames in the street are the RSX commands' (20 to 24 ms); no other part comes near 16.7 ms. The GPU is almost idle, so a GPU
version of the smoothing would not help 60 much. The next gain would be the vertex cache (34 MB hashed a frame in the village).

## 30 against 60, same input (roof save, port/game_script.cpp)

Input goes by the game's own clock (SLY4_SCRIPT), the record is one line a frame.

| Check | 30 | 60 | Difference | Why |
|---|---|---|---|---|
| Run, 1 s | 4.110 m | 4.106 m | -0.1% | |
| Run back | | | -0.5% | |
| Jump height | 2.098 m | 2.097 m (2.017 before) | 0 (-3.9% before) | corrected, below; the next four rows are from before that |
| Jump air time | 0.817 s | 0.817 s | 0 | |
| Double jump height / time | | | -1.1% / +2.8% | the step |
| Running jump length / height / time | | | +0.2% / -3.8% / +2.1% | the step |
| Running double jump length / height / time | | | -1.8% / -0.9% / +2.8% | the step |
| Fall from a ledge (runs 093, 094) | 3.20 m, 0.534 s | 3.18 m, 0.534 s | -0.6% / 0 | |
| Camera turn, stick held | 106.4 and 107.0 deg/s | 106.4 deg/s (119.6 before) | 0 (+12% before) | corrected, below |
| Walking characters (museum hall) | 2.48 to 2.49 /s | 2.48 /s | 0 | |
| Timers, sweeps, animation clocks (4 places) | | | 0; none at double | the scan below |
| Physics step | whole step in 4 passes | the same | 0 | read from the solver: 8.34 and 4.17 ms a pass |
| Particles: water splash (run 133) | 4260 white pixels at most | 2538, 3028 | not more at 60 | emitters add rate * step |
| Opening film | | | same picture at the same second | runs 063, 064 |

**Camera.** The set speed is 150 deg/s at full stick ([follow camera + 0x2A4]), times the stick after its dead zone (0.829 here): 124 deg/s.
The camera is a Havok body on an arm around its target, with an angular damping of 7.0 (half float at body + 0x196). Havok takes the
damping as 1 - 7 * step: 0.766 at 30 and 0.883 at 60. The spin recorded in the body times that is 106.3 and 119.9 deg/s, against 106.4
and 119.6 measured. So 60 is nearer to the set speed, and the difference is the game's own. The camera also has a smoothed copy of the
step, which takes about 2 s to settle after a change of rate: do not measure sooner (a first figure of +16% had that error in it).
**Corrected** (port/camera_step.cpp, run 114): the camera's update, 0x102BE8, is called through a pointer, so the port's own function takes its
place, raises the damping to 7 * (2/59.94) / step for steps shorter than 30 fps has, and calls the game's. 1.5 s of full stick: 158.3 deg at 60,
156.8 and 157.4 at 30. At 30 nothing changes. SLY4_CAMERA_30=0 leaves the game's own.

**Jumps (corrected, port/jump_step.cpp, on since the exe of 03:40 on 2026-12-27).** The character controller's update (0x269860, called through a pointer
only) takes gravity (22.0 m/s^2) off once a frame, and Havok then moves the body by that speed for the whole frame. So after t a launch at v is at
v * t - g * t^2 / 2 + g * step * t / 2, and the last part is half as much at 60. The port raises the first jump's launch speed (controller + 0x2A4) by
g * step / 2 = 0.184 m/s. The second jump's speed (0x149F98, + 0x254) is set after Havok has moved the body, so gravity comes off before it counts, and it is
lowered by the same amount. Only when a frame lasts one vblank: at 30 and in late frames nothing is touched. SLY4_JUMP_30=0 turns it off, SLY4_JUMP_LOG=1
prints every character in the air (work/tmp/airs.py reads it).

| (runs 242 to 257) | 30 | 60 before | 60 now |
|---|---|---|---|
| Single jump, height / air time | 2.098 m / 0.901 s | 2.017 / 0.867 | 2.097 / 0.884 |
| Double jump | 3.240 m / 1.268 s | 3.212 / 1.285 | 3.232 / 1.268 |
| Running jump, length | 5.531 m | 5.362 | 5.450 |
| Running double jump, two lengths | 5.84, 6.37 m | 5.91, 6.46 | 5.86, 6.40 |
| Trampoline (the drum in Japan) | 5.355 m / 1.40 s | not measured | 5.355 / 1.40 |
| Falls of 2.98, 3.48 and 6.47 m | 0.534, 0.567, 0.768 s | | 0.517, 0.567, 0.767 s |
| Murray, single / double | 2.098 / 3.240 m | 2.017 / 3.212 | 2.097 / 3.232 |

Who else runs this code: every character controller. Guards' jumps have gravity 0 in it (their animation moves them), so they are not touched; nothing but Sly's
and Murray's jumps was corrected in any log. Landings, 60 with the fix against 30 (work/tmp/land.py, landcmp.py): spire and beam 69 of 72 tries end the same,
rope 40 of 42. At the very edge of reach 5 to 10 cm remain (spire, 36 tries: 19 and 18 caught at 30, 14 and 14 at 60, 9 at 60 before): both rates lie on one curve
of reach against upward speed, but at 30 the button is read with a speed one slow frame older. Left alone: that is when the button is read, not the jump.

**Scan** (work/tmp/tvscan.py, tvrep.py, tvwalk.py): in one run at 30, then 60, then 30, every float and whole number in 216 MB of the
game's memory that moves steadily. Roof, guards, Murray's street and museum hall: no float runs at double speed at 60. What doubles is
frame numbers, serial numbers of jobs, and a few 16-bit countdowns by frame (from 65535, about 30 in all, e.g. 49E3E870): what they are for
is not known; none showed on screen. Not covered: things that did not move during the scan.

## Things that step at 30 a second

**The map's blue flash (fixed, port/flip_book.cpp).** Animated objects are posed by 0x34E4C8 from keys 1/30 s apart. Pieces 96 to 105 of the map (108 in
all) face away, face the player for one key and face away again: a flip-book. At 60 every second frame lies halfway, the pieces edge-on, and the flash
blinked. Rule (port/flip_book.h): a piece that turns more than 60 degrees in one short frame keeps the pose shown last for that frame, never twice running.
Before and after, 4 openings and closings: 9 to 10 solid frames a flash, 165 ms, as at 30. Test: port/tests/flip_book_test.cpp, 9 passed. SLY4_FLIP_BOOK_30=0
turns it off, SLY4_FLIP_BOOK_LOG=1 prints what is held.
**Only for the menus' list.** 0x34E4C8 is called for two lists: the world's (0x34F430: Sly 206 pieces, guards 97, small animals 25) and the menus' (0x34F4E8: the
map). The builds of 21:55 to 22:29 on 2026-12-26 held pieces in both, so Sly's arm could stay one frame behind in a cane swing (60 to 127 degrees a
frame, run 151). Since 22:29 the caller is checked: in run 152, the same moves, only the map's pieces were held.

**The frame number** (0x11DE094) is read in four places only (work/tmp/framenum.py): 0x5DB7F4 counts it up; 0x54101C and 0x598994 ask "already done this frame";
0x25218 sets a mark on lights of type 5 in every fourth frame, which comes twice as often at 60 (read; probably a check done in turns, and nothing that shows).

**Fixed 1/30 or 1/60 s in the code** (work/tmp/fixedstep.py: 18 places, 3 of them in libraries): mostly starting values, limits and clamps. Two did not follow the
step. Both belong to the ships of Bentley's hacking game, System Cracker (type SYSTEMCRACKERSHIP; objects hold the class table 0xB14CD8), and both really
ran twice as fast at 60. **Corrected, port/ship_sway.cpp**, on since the exe of 04:04 on 2026-12-27; only when a frame lasts one vblank; SLY4_SHIP_30=0 turns it off:
- The "five linked parts" (0x185D18, called by the ship's update 0x187690) are five springs: the ship's body and four feet, which sway behind its movement
  (stiffness 200, damping 10 and 5, a fixed 1/60 s a frame). After the same stop (hackgame save, tank): one swing took 0.45 s at 60 and 0.9 s at 30. Halving the step
  alone would damp too much, because the game's way of stepping takes away some damping; the port uses the stiffness and damping for which two half steps are one whole step
  (206.65 and 8.59, 202.12 and 3.36). Now the peaks after a stop are 1.21, -0.98, 0.81 at 60 and 1.22, -0.99, 0.82 at 30 (runs 264 to 266). The ship's tilt closes 4% of the
  gap a frame; at 60 it is 2.02% now (by the formula, not measured).
- The "green and orange wave" (0x180218, 0x180F18, drawn by 0x18D200) is the shimmer of the lasso of **Sly's ship** (the SystemCracker_ShipSly definitions are the only
  ones with the flag 0xB8A0F299; ship + 0x628). The counter 0xF649A4 gave 1.99 a second at 60 and 1.03 at 30; now 0.97 to 1.00 and 0.97 to 1.01. Our saves only have the tank stage, so
  I measured it by setting the lasso flag on the tank in my own test run (work/tmp/lasso.py). Sly's ship itself, in later hacking jobs, has not been seen.

**What blinks on screen** is looked for with work/tmp/blinkrec.py: spots that change and change back on every second picture. The map before the fix: 5317 spots at
the worst moment (of 57600), after it 40 to 50; the game's own shimmer at 30 reaches 72. Looked at by eye because over 120, and no fault: the
binocucom's picture noise (random by design), the pause menu's blinds unfolding, leaves going past the camera. List: work/tmp/blink.txt.

## Scenes against their sound, 30 and 60 (2026-12-27, runs 276 to 299)

Measured inside the port, not by ear: SLY4_SCENE_LOG=<file> (port/scene_log.cpp) writes every step of a scene, every sound that starts or ends and every film
picture with the wall clock, the count of sound blocks mixed (187.5 a second) and the game's own clock; AUDIO_WAV records the mix. Tools: survey.sh, scenecmp.py,
scenesound.py, filmfit.py, clipstart.py, soundcount.py in work/tmp; recordings in work/scenes.

| Scene | Result |
|---|---|
| Opening films (Bink) | picture against sound at the end: -0.3, -1.1 and -0.6 ms at 60 (three films, up to 122 s, no picture skipped), -0.4 ms at 30 (the first two; the third was not measured at 30); no drift |
| Warehouse (Murray and the rats, drawn by the engine, 71 s) | picture clock against sound: 15 to 53 ms at 60, 51 to 95 ms at 30, only from single long frames (the game counts at most 67 ms for one frame). 272 of 284 steps the same; animations 60 against 30: -3 ms on average (-37 to +5); its 24 voices start -5 to +21 ms apart, the first one +48 |
| Murray's street, 38 s of spoken lines with hints | voices start 0.0 ms after their command at both rates (once -5.3); lengths the same within 16 ms; clock against sound moves at most 3 ms at 30 and 13 at 60 |
| Alley after the films ("Museum Heist", 9 voices, 52 s, runs 299 and 300) | clock against sound moves at most 18 ms at 30 and 31 ms at 60; no step more than one 30 fps frame apart |
| Save "key" (one voice line after loading, runs 306 and 307) | voice 0.0 ms after its command at both rates; the picture clock falls 0.24 s behind the voice in the first 4 s at 30 and at 60, from the long frames right after loading |
| Save "bentley" (two lines, runs 309, 310) | voices 11 and 5 ms apart; clock against sound at most 2 ms |
| Save "hacked" (64 steps, 43 s, runs 318, 319) | the 5 voices 0 to 5 ms apart after their commands; one frame of 0.36 s at 8 s, at both rates, puts the picture clock 0.3 s behind the sound; after it no more than 20 ms |
| Save "dock" (two lines, runs 320, 321) | the first line is asked for while the level still loads: starts 80 ms later at 60 (one run each); the second -5 ms |
| Roof, ledge, yard, junction, guard, Japan, skylight, metro, sewer, hatch, laser | no spoken scene starts from these saves by itself |

A step of a scene ends on a frame, so over a long scene 60 runs a little ahead of 30 in the wall clock (117 ms after 55 s). Sound and picture do so together.
**Not a fault:** the first line in Murray's street seemed to have a pause 0.1 s shorter at 60, and all recordings a silence of about 3 s after loading: that is the pause
menu, which work/tmp/loadsave.sh opens. The speech goes on exactly where it stopped.

**Sounds asked for and not played.** The game starts all sounds in one function (0x444630); a test copy of the exe (work/diag, built by work/tmp/build_diag.py, never the play
exe) writes the outcome of every call (SLY4_SOUND_STARTS). Out of range is normal; of the rest: the table of 256 sounds was never full (at most 26 used in the street), none was lost, and
the library refused only the second of two equal sounds asked for in the same frame (at the same moments at 30 and 60). "Too quiet" are sounds near the edge of their range.
Played, 30 against 60: street 192 and 203 against 198, warehouse scene 85 against 83.

**"Bailing on wait for Async File group stream [UNKNOWN]"**, once after the alley scene, at 30 (run 300) and at 60 (run 299) alike: the game loads the sound of the next scene
(sound 52 of the Paris bank, Prologue_SlyHelicopter_Start_foley_stem_Shot01.xvag, 14.15 s of movement noises; the file is on the disc and sound) and gives up after 5 s. In both runs the box
"The icon to the left indicates the game is saving" stood open, as nobody pressed X.
**Confirmed in run 323** (60, X pressed at once): no such message, and the next scene's sound (definition 484CE770) loads and is used. Not a fault of the port.
Tools: work/tmp/banknames.py (files behind the sounds of a bank in memory), streamwatch.py (queue of streams), xvag.py (length of a stream file).
What this cannot show: a sound that the game never asks for.

## Particles and coins, 30 and 60 (2026-12-27)

From the game's own values (SLY4_PARTICLE_LOG, partcmp.py): births a second, speed and lifetime of every effect that runs at both rates. Title 343 effects, Japan 254, Murray's street 386,
warehouse 385: the middle ratio 60 / 30 is 0.999 to 1.002 in all of them. Between two runs at 60 the spread is 0.88 to 1.16 in the warehouse, so most single
differences are chance. About 10 short-lived kinds differ the same way everywhere (0.25 s at 8 a second: 5.96 against 7.87 births a second; 0.1 s at 32: 29.92 against 27.91). That is
rounding: a life ends on a frame and an emitter has a cap. The rule alone (work/tmp/caprule.py, nothing fitted) gives 5.97 / 7.88 and 29.97 / 27.94. As many are alive at once at both rates; left as it is.
Six more places (key, bentley, hacked, dock and others) give the same. In the dock Murray's fight goes differently each run, so its burst effects cannot be compared one to one.

**Coins (and health) flew to Sly too fast at 60: a real fault, fixed.** In the last part of a coin's way the game moves it each frame by a share ease(t / 2 s) of what is left, with no
time step (0x200D98, state 5, settings +0x19C), so twice as many frames bring it in sooner. port/coin_home.cpp replaces that function (reached through one pointer only, the class table at 0xB190B4): for
a frame of one vblank the share b becomes b / (2 - b), which keeps the size of the circle a coin flies (simulated from 400 starts: 0 to -17 ms against 30; without it up to -200 ms). Speed, turn and timer were right already.

| Flight to Sly | s |
|---|---|
| 30 (run 297, two coins) | 0.934, 0.934 |
| 60 without (runs 296, 301) | 0.717, 0.734, 0.767 |
| 60 with the fix (runs 304, 305, one coin each) | 0.951, 0.951 |

The throw is the same at both rates without a change: pull 14.8 against 14.7 m/s2, height 7.6 to 8.0 against 7.7 to 8.0 m, pop 0.584 against 0.567 s (one frame). At 30 nothing changes. SLY4_COIN_30=0 turns the fix off.

## Open

- Not compared: the helicopter scene (recorded at 60 only, work/scenes/nx_60), what follows the ledge (truck, "Job Failed"), junction to the drawn film, the films of Japan;
  hack, hackgame and lastgate say one or two lines each, recorded at 60 only. The third film at 30.
- A scene that asks for 30.
- The first look round after loading a save had 5 and 8 frames of 67 ms or more within 1.5 s (runs 113, 114; the same turn later had none). Cause not looked for.

## Long run and what it showed (run 092, 15 min in Japan's village, always moving)

No crash, clock x1.00, no gap in the sound, at most 2,205 MB, 310 pictures without tile seams. Up to 756 s of play: 59.4 fps, 99.8% of
frames in one vblank, 99th percentile 19.9 ms, mean of the worst 1% 34.9 ms. About 0.65 s stand still each time Sly is knocked out and put back,
8.5 s loading when leaving the hideout. From 887 s to the end it ran at about 45 fps.

**Not seen again** in 26 minutes at 60 in the village (run 134, build of 20:32): 59.5 fps to the end, no freeze.

**The dip to 42 to 45 fps** (also in runs 093 to 095, gone again in 096 and 098) is the smoothing's copy of the picture from the card to guest
memory: 6 to 8 ms a frame instead of 1.3. Not the place (the same spot held 60 at other times) and not the cores the game runs on
(work/tmp/aff.py). The copy waits for the card, and the card's clock decides how long: 2.6 ms at 735 MHz (P8), 1.3 ms at 1,600 MHz (P5),
run 099. An even lower clock would explain 6 ms: inferred, not caught. The card clocks down because the game hardly loads it.

**Handing the card its work earlier** shortens that wait (work/tmp/sub.sh, Murray's street, one run each):

| RSX_SUBMIT_EVERY | copy out, ms a frame | fps, frames in one vblank |
|---|---|---|
| 256 (ps3recomp's default) | 2.26 | 59.7, 99.6% |
| 96 | 1.69 | |
| 48 | 1.27 | 99.8% |
| 48 with RSX_SUBMIT_IDLE=1 | 1.29 | 59.9, 100%, worst 1% 21.8 ms |

port/main.cpp sets 48 with IDLE unless the variables are set already.

## The second freeze: two signals to one smoothing worker merge (run 167; cause found, fixed in port/smoothing_start.cpp)

Run 167 (60 fps, Japan, build of 22:29): last smooth frame at 23.1 s, as the level faded in; two more frames after 5 s waits, then none. No SPU halt.

**What the snapshot shows** (work/logs/run/run_167_ls/mem_freeze.bin; scripts work/tmp/ring167.py, spurs167.py, mlaa_cmp.py, mlaa_t.py):
- The RSX waits for label 0xFB = 69; it holds 68. `[SEMA] acquire off=0xFB0 ... gave up` in the log is this freeze's mark.
- 0xFB is written by the edge smoothing (taskset 0x40822400, 5 workers). Workers 0, 1, 2 and 4 wait at the first barrier of job 69 (0x40823D00, count 4 of 5).
  Worker 3 sleeps in cellSpursWaitSignal at the top of its loop (LS 0x31AC). One signal is one job; the loop has no other check.

**Cause.** A SPURS task has one signal bit. The title's start sets it (0x60E09C, five cellSpursSendSignal), and so does Sony's task barrier when it wakes its
waiters (LS 0xABF0 in the workers' program). After the last barrier of a picture worker 0 writes the "done" word (0x1163FB0); the main thread looks at it every
30 us (0x60E050) and sends the next starts at once. A worker that has not used its wake-up from that barrier by then has its bit set already, the start changes
nothing, and the worker wakes once instead of twice. An SPU uses the wake-up within microseconds. Here the worker is a Windows thread and can be held up for longer.
It is in the title's own design, not in the emulation of the signals; only the time the PC takes opens the window. It needs the main thread to be waiting
for the picture before, so it is likeliest when a level loads. Not tied to 60 fps by its nature; whether it ever happened at 30 is not known.

**How it was shown.** SPU_LLAR_JITTER=40822400,50,2000 holds up one in 50 looks at the taskset for 2 ms (or 300 us):
| | without the fix | with it |
|---|---|---|
| spurs_test, the title's workers and its way of waiting, 3,000 pictures a run (work/tmp/smooth.sh, SPURS_WAIT_DONE=1, SPURS_SETTLE=1) | 12 of 12 froze (picture 7 to 733) | 0 of 12 |
| the game, 60 fps | froze after about 440 pictures, same log lines as run 167 (run 224) | runs 225 and 226 clean |
SPU_LINE_RING=40822400 (the last 1024 writes of the taskset) shows it in the bench: signalled 78000000 when the five starts come.
Without artificial pauses the old way passed 4 x 9 minutes in the bench, 2,500 fresh starts and 40 level loads, so clean runs alone prove little here.

**Fix.** port/smoothing_start.cpp sends the starts once all five workers sleep (waiting, and not running, ready or signalled). A wake-up still to come has a
running sender, so that is never true too early. Cost: runs 225 and 226, with the pauses on, 9 and 8 waits in 4,200 starts, 5.8 and 4.7 ms together. After 1 s it says so and starts them
anyway. Without the pauses (runs 227 to 238): at most one wait in 4,200 starts, 30 us at the longest. SLY4_SMOOTH_WAIT=0 gives the title's way back; SLY4_SMOOTH_WAIT_LOG=1 prints counts. **A relift must pass `--hook 0x60E09C`** as well as 0x34E4C8.
Ruled out on the way: a signal refused by the library; the store-conditional not knowing its thread; a lost update of the line.

## The freeze: an SPU stops (cause found, fixed in 86adc16)

`[spu] HALT-ASSERT hlgti pc=0x00F00 img=50`, then `status=0 FAULT`, and the picture stands still for good. Runs 083 (120.6 s), 095 (220.6 s) and
103 (73.7 s), about 3 in 33 runs.

**Cause.** The taskset at 0x43C3A400 is a Taskset2: up to 12 short tasks a frame, some made by other tasks. A task that ends stays marked as running and
enabled until the PPU joins it, and cellSpursJoinTask2 then clears its running bit first and its enabled bit second, each with its own stwcx. (seen
live in the writes of that line, work/tmp/ringlive.py). GETLLAR copies the line without the lock and checks a count before and after, but only
SPU writes moved that count (98f65c6). A copy that read the running set before a join and the enabled set after it passed the check, and the
scheduler (pm_taskset, LS 0xE40) halts its SPU when a task is running but not enabled. The three saved copies are exactly that.

**Fix.** Every announced write moves the count (spu_coh_wrote, called by spu_coh_notify_write and _except, under the lock-line lock).

**Test.** resv_race_test join 5000000: 814, 1,081 and 843 bad copies in about 80 million reads each before, 0 in 258 million after.

Not the cause: the SPU functions compiled whole. The hole is as old as the copy without the lock; the three runs after run 072 were chance or timing.
Wrong turns, so they are not taken again: the running set is not cleared by the SPU that ran the task, so a stale one is not that SPU's own
old read; and a first stress test with the older taskset type (spurs_test SPURS_TASKS, 12 million tasks) could not show it, as nobody joins there.
work/tmp/line_ring.patch is the recorder for one line that showed who writes it (not in the build).
