**New in 0.1.4**

- Steadier 60 at 2x and 3x, and whenever Edge Smoothing is SMAA, FXAA or Off. The game no longer copies every
  picture out of the graphics card for a smoothing step it does not use there.
- The Binocucom now runs at 60. The game itself dropped to 30 whenever it was up. Photo jobs have not been tried with
  it yet, so please say if something looks wrong there.
- Less crackling in the sound when the processor is busy. If you still hear it, please send the newest log.
- Less slowdown with ReShade, which RecompLauncher's Looks use.
- If 60 still drops for longer stretches, please send the newest file from the `logs` folder with your report, and
  say which processor you have and whether you play with a Look or ReShade.

**From 0.1.3**

- In Japan, the screen no longer goes black while Rioichi runs. Thank you for the report. His leap between
  spires has not been tried yet, so please say if something looks wrong there.
- Fewer short freezes. The game now keeps the shaders it has made, so a place you have already played no longer
  stops for them. The first start after this update still makes them once.

**From 0.1.2**

- Experimental: the game can show the messages of an [Archipelago](https://archipelago.gg) game ("You sent 100 Coins to Nic") and a
  tracker in the pause menu. It is off at first: Options, PC, Archipelago. It needs the Sly 4 world for Archipelago, 0.2.0 or newer, which is a
  separate file and still being tested. The server's address and your name go into that world's client.
- 3x resolution is sharper on a 1440p screen, and 2x is sharper on a 1080p screen.
- The game writes a log to its `logs` folder at every start and keeps the newest 10. It names your processor,
  memory and Windows version, and shows how busy the processor and graphics card are. Please send it with a report.

**From 0.1.1**

- Setup no longer stops on PCs whose Windows cannot unpack `.7z` files ("LZMA codec is unsupported").

Sly Cooper: Thieves in Time as a native Windows program. It is built on your PC from your
own copy: the US PSN version (NPUA80875), as the `.pkg` file with its `.rap` licence file, and PS3 firmware 4.93.
No game files are included.

**What works**

- 30 frames a second like the PS3, or up to 60 at the right speed
- 2x and 3x resolution with edge smoothing
- PC settings in the game's own menus, with keys and buttons you can change
- PS4 controller, keyboard and mouse
- Easy Setup in RecompLauncher, or `Setup.cmd` without it

**Good to know**

- The Paris prologue has been finished, and the hideout and village in Japan work. No job in Japan or later
  has been played yet, so expect faults there.
- Some scenes ask you to tilt the controller. That works by script with the right stick, but the motion sensor has
  not been tried with a real controller. Xbox and PS5 controllers are untested too.
- Windows only. Setup has been tried on one PC.

**Thank you**

To Ned Heller (sp00nznet) and everyone who built [ps3recomp](https://github.com/sp00nznet/ps3recomp): without
your work there would be no port. To soyjxck, whose ps3recomp fork this one starts from. To Matheus Vieira
(mvieira-hub), whose [sly4-port](https://github.com/mvieira-hub/sly4-port) and its open notes showed the way more
than once. To the RPCS3 team. The full list is in
[CREDITS.md](https://github.com/poststructural/SlyTiTRecomp/blob/main/CREDITS.md).
