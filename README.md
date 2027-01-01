# Sly Cooper: Thieves in Time on PC

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

Sly Cooper: Thieves in Time (PlayStation 3, 2013) running natively on Windows. The game's own code is
translated and compiled on your PC, from your own copy. This is the Sly4Recomp port.

It is unofficial. It is not affiliated with or endorsed by Sony. **No game files are included.** You need
your own copy of the game.

## What you need

- The **US PSN version**, NPUA80875: the `.pkg` file and its `.rap` licence file. No other region and no
  disc version works.
- The PS3 system software, `PS3UPDAT.PUP`, version 4.93, from Sony.
- Windows 10 or 11, 64-bit.
- A processor with AVX2 (about 2013 or newer).
- A Direct3D 12 graphics card.
- 16 GB of memory.
- About 35 GB of free space during setup and 18 GB after it.
- Internet during setup. It downloads about 1.4 GB of build tools.

## Start

1. Download the zip from the **Releases** page (or choose **Code** and **Download ZIP**), and extract all of it to a folder of
   your own, for example `C:\Games\Sly4`. Not in OneDrive or Program Files.
2. Double-click `Setup.cmd`. Windows may warn you, because the file is not signed: choose **More info** and
   **Run anyway**. Pick your three files, accept Microsoft's licence for the build tools and
   press **Install**. It took 9 minutes on a fast PC; expect half an hour or more on a slower one.
3. Press **Play**.

In RecompLauncher, Easy Setup does the same without the window.

Each step is explained in [docs\SETUP.md](docs/SETUP.md).

## What is in this repository

Everything setup needs: the port (`port`), our changed copy of ps3recomp (`ps3recomp`), a build of SDL 3
(`third_party`) and setup itself. It holds no game files, no code made from the game and none of Sony's keys:
where ps3recomp has keys for encrypted data files, this copy has zeros, because the port does not need them.
Setup does not write into a folder with a `.git` folder in it, so use the zip, not a clone.

## What works and what does not yet

- Runs at 30 frames a second like the PS3, or at up to 60. Jumps and falls behave as at 30 where they
  were measured. At the very edge of reach a jump to a spire can be missed at 60 and caught at 30.
- The Paris prologue has been played through by script, up to the hideout and the village in Japan.
- **No job in Japan or later has been played yet.** Expect faults there, and tell us.
- Drawing at 2x and 3x resolution works. Edge smoothing is the game's own at 1x and SMAA above that;
  you can also choose SMAA, FXAA or off.
- PS4, PS5 and Xbox controllers are supported. Only a PS4 controller has been tried so far, and its
  motion sensor has not: the right stick does the same job. Keyboard and mouse work.
- Shadow edges are softer than on the PS3. Turn "Soft Shadows" off to have the original ones.
- A few things may look different from the PS3. Not all have been compared.
- Setup has not been tried on a second PC, on Windows 10, or with other graphics cards.

## Controls

| Action (PS3 button) | Keyboard and mouse |
|---|---|
| Move | W A S D, hold Ctrl to walk |
| Camera | Mouse, or I J K L |
| Jump, confirm (Cross) | Space |
| Grab, climb, back (Circle) | E |
| Cane attack (Square) | Left mouse button or F |
| Triangle | Right mouse button or T |
| L1, R1 | Q, R |
| L2, R2 | Z, C |
| L3, R3 | X, V |
| D-pad, menus | Arrow keys |
| Pause | Enter or Escape |
| Map | Tab |

Click in the game window to use the mouse for the camera. Escape gives it back. Controllers have the
PS3 layout (on Xbox, A is Cross and B is Circle). You can change every key and button in the game
under Options, PC, Controls.

**Settings** are in the game under Options, PC: frame rate, window mode and size, V-Sync, resolution,
edge smoothing, soft shadows, controls, FPS counter, skipping the logos and what happens when the game is
in the background. They are saved in `settings.ini` beside the game. Delete that file to start over.

**Archipelago (experimental).** The game can show the messages and a tracker of an Archipelago game. It is off at first: see
[docs/archipelago.md](https://github.com/poststructural/SlyTiTRecomp/blob/main/docs/archipelago.md).

The game saves by itself at certain points. Quitting does not save.

## Reporting a problem

Press **F9** at the moment something looks wrong. It marks the time in the log and takes pictures. Then
send the newest files from the `logs` folder, with what you did and when, to the Issues
page of the repository. For a problem in setup, send `setup-work\logs\setup.log`. Look through a log before you
send it: it can contain your Windows user name. Never send your `.pkg`, `.rap` or firmware file.

## Thanks

See [CREDITS.md](CREDITS.md).

## Licence

The port's own code is under the [MIT licence](LICENSE). The projects included here keep their own licences; see
[CREDITS.md](CREDITS.md). None of this covers the game or Sony's software, which are not included.
