# Setting up

Setup turns your own copy of the game into a PC program. Nothing needs to be installed first, and it
does not ask for administrator rights or change the registry.

## Before you start

You need three files of your own:

| File | What it is |
|---|---|
| `.pkg` | The US PSN download of the game, NPUA80875, 16.8 GB. Setup only reads it. |
| `.rap` | The game's licence file, exported from your own PS3 (that needs custom firmware). |
| `PS3UPDAT.PUP` | The PS3 system software, 197 MB. The window's **Get it from Sony** button opens Sony's page. |

Put the zip's folder somewhere of your own with a short path, for example `C:\Games\Sly4`. It must not be
in OneDrive or Program Files, on a FAT32 drive, or in a path longer than 80 characters. Extract the whole
zip first: right-click it and choose **Extract All**.

## Running it

Double-click `Setup.cmd`. A text window gets a private copy of Python (about 47 MB, once), then the
setup window opens. If your three files sit beside `Setup.cmd`, and there is one of each, they are filled
in for you. Each file is checked as soon as you pick it.

Tick the box for Microsoft's licence
(<https://go.microsoft.com/fwlink/?LinkId=2179911>) and press **Install**.

## The steps

The times are estimates for a mid-range PC, about 25 minutes in all. A fast PC (Ryzen 9 9900X, fast
internet) took 9 minutes. The window shows the time left.

| Step | About | What happens |
|---|---|---|
| Checking your PC and files | seconds | Processor, memory, space, and that the files are the right ones |
| Getting the build tools | 6 min | Downloads, about 1.4 GB (table below) |
| Unpacking your game | 3 min | Unpacks the package and decrypts what is needed |
| Translating the game's code | 3 min | Turns the game's PS3 program into source code |
| Building the game | 12 min | Compiles it. Your PC is busy; you can keep using it |
| Tidying up | seconds | Deletes the big temporary files |

## What is downloaded, and from whom

| What | From | For |
|---|---|---|
| Python 3.12 | python-build-standalone, on GitHub | running setup |
| CMake 3.31 | Kitware, on GitHub | building |
| Ninja 1.13 | the Ninja project, on GitHub | building |
| LLVM 23 (about 900 MB) | the LLVM project, on GitHub | the compiler |
| C++ headers and libraries, Windows SDK (about 200 MB) | Microsoft's download server | building |
| RPCS3 (37 MB) | the RPCS3 project, on GitHub | decrypting your files, then deleted |

Every download is checked against a fixed checksum. Nothing of the game, no firmware, licence or key is
downloaded.

**About RPCS3.** RPCS3 is a PlayStation 3 emulator. Setup uses it for one job: opening your encrypted
files with your licence and your firmware file. It runs without a window, in setup's own folder. Your
licence is copied only into that temporary copy. When the job is done, setup deletes it. An RPCS3 you
may already have is not touched.

## Where things go

Everything stays in the folder you extracted.

| Path | Holds |
|---|---|
| `Sly4Recomp.exe`, `libsre_image.bin` | the game program built for you |
| `game\` | your unpacked game |
| `saves\` | your saves |
| `gamedata\trophies\` | your trophies |
| `settings.ini` | your settings |
| `logs\` | logs of your play sessions |
| `setup-work\` | setup's Python, its log and notes of where your files were |

After setup you can move your `.pkg`, `.rap` and firmware file elsewhere. **Make a desktop shortcut** in
the setup window adds one to your desktop; `Setup.cmd` also offers **Play**.

## Stopping and carrying on

You can cancel or close the window at any time. Start `Setup.cmd` again and press **Install**: finished
steps are kept and checked, and it goes on from there. **Set up again** starts the whole thing over, for
example after you got a newer download. Your saves stay.

## When something goes wrong

The message says what to do. The common ones:

| Message about | Do this |
|---|---|
| The package is cut off or damaged | Download or copy the `.pkg` again |
| Another region, a disc copy or an update | Use the full US download version, NPUA80875 |
| The licence does not belong to this game | Pick the `.rap` that came with your purchase |
| The firmware is too old, cut off or different | Get version 4.93 from Sony |
| Not enough space | Free space on that drive, then Install again |
| Ran out of memory while building | Close other programs, then Install again |
| Folder in OneDrive or Program Files, path too long, FAT32 | Move the whole folder, then start `Setup.cmd` |
| A download failed | Check the internet connection, then Install again |
| `vulkan-1.dll` or the C++ runtime is missing | Update the graphics driver, or install what the message names |
| Something was blocked or a file vanished | Look at your antivirus. Allow the folder, then Install again |

The full log is `setup-work\logs\setup.log` (**Open log** in the window). It can contain your Windows
user name and folder names. Remove them before you send it to anyone.

## Removing it

Delete the folder. Keep `saves\` if you want your progress. If you made a desktop shortcut, delete it too.
Setup installs nothing else.

## How setup works

The game was written for the PS3's processor, which a PC cannot run. Setup unpacks your package, has
RPCS3 decrypt the program, the archive and one system library from your firmware, and then translates
that code, instruction by instruction, into C++. The translation is compiled together with a runtime
that stands in for the PS3 (graphics on Direct3D 12, sound, input, saves). The result is an ordinary
Windows program. The download holds only the tools and our own code; everything made from the game is made
on your PC and stays there.

A launcher can run setup without the window:

    setup\prepare.cmd --prepare --game=<pkg> --rap=<rap> --firmware=<PUP> --accept-build-tools-licence --json

with one JSON line per message (`--progress-lines` gives plain lines instead). Exit
codes: 0 ok, 2 wrong files, 3 PC not suitable or disk full, 4 no internet, 5 failed, 130 cancelled.

## Making the zip

For whoever maintains the port:

    python setup\package.py [--out work\setup\out] [--version X]

It takes committed files of the port and ps3recomp, plus `third_party\sdl3`, and checks every one. It
writes nothing and lists what is wrong if it finds anything that is or looks like Sony's or the game's,
translated code, a game shader, a constant that could be a key, personal data, an unexpected binary or
a file off the allow list. Constants that a person has looked at are listed in `REVIEWED` in
`setup\package.py`; a changed value stops the build again. `--working-tree` takes `setup\` and the
documents from disk, for trying changes before they are committed. Names that must never appear can be
listed, one per line, in `work\setup\private_words.txt`. `MANIFEST.json` in the zip says where each file
came from.
