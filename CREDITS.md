# Credits

This port stands on the work of many people who shared it freely. Thank you, all of you.

## The toolkit

**[ps3recomp](https://github.com/sp00nznet/ps3recomp)** by **Ned Heller (sp00nznet)** and its
contributors is what makes the whole thing possible: the tools that translate PS3 code and the runtime
that stands in for the console. MIT licence, Copyright (c) 2026 Ned Heller / sp00nznet. Our copy came
from [soyjxck/ps3recomp](https://github.com/soyjxck/ps3recomp), with thanks to soyjxck, and carries our
own changes.

Thank you to its contributors: Caner Saka, Jonathan Del Corpo, sagemono, Paulo Adriano Alves, gnome41,
Lucas Picoli, slushiimusic, lilbeefaroni, tomspilman, Filedownloader-tech, gabryboy12-ai, André Brum,
Kurtisone, undecuple, robbe1912, tekulvw, Noah Peterson, erikomis, deucebucket, bojogon7, n0madic,
kalpakprod, rigaz29, MaChInEgUn3, xuxinsss, feanor-noldorin, Tzeentchnet, DriifterSelf, MaxLeiter,
MatRanc, StepanovGV2021, ohkora, mmkzer0, Dustin Robson, pedrowallybandeira, zeropaulsy, CapTiveEel20
and Lincoln16yyy. Their work is described in `ps3recomp\CONTRIBUTORS.md`.

## Another port of this game

**[sly4-port](https://github.com/mvieira-hub/sly4-port)** by **Matheus Vieira (mvieira-hub)** is a separate
native port of the same game, with a Vulkan renderer (MIT licence). Its published notes on how the game starts,
plays its films and uses the SPUs helped us find and fix several faults. Thank you for writing them down.

## Archipelago

The experimental messages and tracker are for [Archipelago](https://github.com/ArchipelagoMW/Archipelago), the multiworld randomizer by its many
contributors (MIT licence). None of its code is in the port. Thank you for building something so many games can share.

## Parts inside the toolkit

| What | By | Licence |
|---|---|---|
| Tiled-memory address math from [envytools](https://github.com/envytools/envytools) | Marcelina Kościelnicka and others | MIT |
| Vulkan upscaling code adapted from [TotK Recomp](https://github.com/valentderah/totk-pc-recomp) | Valiantsin Dzerakh | MIT |
| which builds on Savage Wind Recomp | Revivedx and its contributors | MIT |
| [stb_image, stb_image_write, stb_truetype](https://github.com/nothings/stb) | Sean Barrett and others | public domain or MIT |
| FidelityFX API headers and FSR 1 | Advanced Micro Devices | MIT (see the files in `third_party`) |
| [SMAA](https://github.com/iryoku/smaa), for edge smoothing | Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez | MIT (`third_party\smaa\LICENSE.txt`) |
| XeSS headers | Intel | Intel Simplified Software License |

## In the download

| What | By | Licence |
|---|---|---|
| [SDL 3](https://libsdl.org), for controllers | Sam Lantinga and the SDL team | zlib |

## Fetched by setup

| What | By | Licence |
|---|---|---|
| [RPCS3](https://rpcs3.net), used to decrypt your files | the RPCS3 team | GPL 2.0 |
| [python-build-standalone](https://github.com/astral-sh/python-build-standalone) | Gregory Szorc and Astral | MPL 2.0 |
| [Python](https://python.org) | the Python Software Foundation | PSF licence |
| [CMake](https://cmake.org) | Kitware and contributors | BSD 3-Clause |
| [Ninja](https://ninja-build.org) | the Ninja contributors | Apache 2.0 |
| [LLVM and Clang](https://llvm.org) | the LLVM project | Apache 2.0 with LLVM exceptions |
| Visual C++ and Windows SDK files | Microsoft | Microsoft Visual Studio Build Tools licence |

RPCS3 deserves its own thank you. Years of careful work by its team are why anyone can understand this
console as well as we do now.

## Setup

- The way setup downloads its tools and keeps the build away from the rest of the PC is adapted from
  **[infamous2-port](https://github.com/SamiEnazi/infamous2-port)** by **Sami Enazi** (MIT licence,
  Copyright (c) 2026 Sami Enazi). Thank you for showing how friendly such a setup can be.
- Getting Microsoft's build files without an installer follows **portable-msvc.py** by
  **Martins Mozeiko** (public domain). Thank you.

The MIT licence of infamous2-port:

> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
> associated documentation files (the "Software"), to deal in the Software without restriction, including
> without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
> following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial
> portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
> LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
> NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
> WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
> SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## The game

Sly Cooper: Thieves in Time was made by **Sanzaru Games**, carrying on the series **Sucker Punch
Productions** created, and published by Sony. Thank you for a game worth keeping playable. Sly Cooper and
all related names belong to their owners. This port is not affiliated with or endorsed by Sony.
