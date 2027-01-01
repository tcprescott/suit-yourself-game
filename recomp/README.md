# Recomp

What it takes to run your own copy of Fortune Street (USA, `ST7E01` rev 0) as a native
program, on top of [WiiCompiled](https://github.com/patchzyy/Wiicompiled) (GPL-3.0).

It builds and runs on Linux, Windows and Apple Silicon Macs.

Nothing here comes from the game. The function map, the translated code and the adjusted
`main.dol` are made on your computer from your own disc, and must never be committed or shared.

## Build

**Only want to play a version that you built yourself?** [Build it yourself](docs/building.md) has the steps for Windows, Mac and Linux. They make
the normal installer. What follows is for working on the game: it builds the program straight from an extracted disc.

You need the .NET SDK (8.0.200 or later, unless you set `CLOUD_BUILD=1`; Ubuntu's own .NET 8 is older), clang, lld, CMake, Ninja and Python 3, plus `sys/main.dol`,
`files/main.sel` and the rest of the disc extracted to a folder.

```sh
git clone -c core.autocrlf=false -c core.eol=lf https://github.com/patchzyy/Wiicompiled wiicompiled
git -C wiicompiled checkout 09784341
git -C wiicompiled submodule update --init
recomp/setup.sh wiicompiled DISC/sys/main.dol DISC/files/main.sel
cmake -S wiicompiled/runtime -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -DMKW_BUILD_PRODUCTS=ON
ninja -C build WiiCompiled
```

On Windows, run `setup.sh` from Git Bash. WiiCompiled's own
`Launcher/Prepare-PortableTools.ps1` and `Launcher/Prepare-Dependencies.ps1` fetch the compiler,
CMake, Ninja and libraries it is normally built with, and `Launcher/Test-Recompilation.ps1` shows
its CMake options.

On an Apple Silicon Mac, install Xcode's command line tools, CMake, Ninja and .NET 8 or later. Use the
same commands without `-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld`, because Apple's clang comes without lld,
and add `-DAURORA_SDL3_PROVIDER=vendor`.
The build also makes `Suit Yourself.app` beside `WiiCompiled`. Both are the same game with the same settings and
saves; the app has the right name and icon in the Dock. Keep it in that folder, because it uses the files beside it.

Set `CLOUD_BUILD=1` for `setup.sh` to also apply the patches used on a machine without a
graphics card: system libraries, a newer C# compiler, faster compiling at `-O1`, and software
rendering when `AURORA_ALLOW_CPU=1` is set.

WiiCompiled keeps `Config.toml` and its logs in `%LOCALAPPDATA%\WiiCompiled` on Windows,
`~/Library/Application Support/WiiCompiled` on a Mac, and `WiiCompiled/` under the folder you start it
from on Linux. An empty `portable.txt` beside the program makes it use a `UserData` folder there instead.

Before running, set `dvd_root` (the extracted disc) and `nand_root` (an empty folder for saves) in
WiiCompiled's `Config.toml`, and put `font_western.bin` and `font_japanese.bin` beside it. These
are the free replacement fonts from Dolphin's `Data/Sys/GC` folder. The game waits forever for a
font if they are missing.

## Features

Each feature has its own page in [`docs`](docs): how to use it, and at the end how it is made. File names there start
from this folder. There is no list of them here on purpose: see [Adding a feature](#adding-a-feature).

## Adding a feature

Several changes are usually under way at once. These keep them out of each other's way:

- Describe the feature in a new page in `docs`, or in its existing one, not in this file.
- Add what players notice to [`docs/changes.md`](docs/changes.md), the list of what differs from the original game, in the same
  pull request. Put it in the part where it fits, not at the end. `tests/disclosed.py` reminds you on GitHub.
- A change to WiiCompiled is a new patch named `patches/50-NAME.patch`, or `patches/50-aurora-NAME.patch` for its
  `aurora-main` folder. `apply_patches.sh` finds it by its name, so there is no list to add it to. If it changes the
  same lines as another numbered patch, give it a higher number than that one. The unnumbered patches come first.
- Put new code in files of its own, and add only the call to a file that others also change. Keep `#include` lines in
  alphabetical order rather than adding them at the end.
- Rules that don't need the game's memory go in a file without it, with a test in `tests/unit`. `tests/unit.sh` finds and
  runs them all, here and on GitHub, and so do the tests of each library in `libs`.
- `apply_patches.sh` also runs on GitHub for each pull request, because two patches can break each other without a merge
  conflict.

## What else is in here

- `patches/fortune-street.patch`: teaches WiiCompiled a fourth game region. Its runtime names every
  system function by its Mario Kart Wii (PAL) address, so most of the patch is a table from those
  addresses to Fortune Street's. Addresses with no counterpart point at unused memory. An address
  `0xF.......` names Fortune Street's own `0x8.......` address.
- `patches/keep-aspect.patch`: makes `force_aspect = true` the default, so a window of another shape gets
  black bars instead of a stretched picture. A `Config.toml` made before this patch keeps its old `false`;
  change it by hand, or with View > Keep aspect ratio.
- `runtime/src/hle/fortune_street.cpp`: replacements only this game needs (system fonts, delivering
  finished disc reads while it waits for a file, the keyboard as a Wii Remote).
- `patches/mario-kart-volume.patch`: turns off a volume control that reads and writes where Mario Kart Wii keeps its
  sound players. In this game that is other memory, and the board list could freeze.
- `patches/windows-exceptions.patch`: lets Windows handle its own exceptions. WiiCompiled ended the game at the first
  one it did not know, which happened whenever Windows' own file window opened.
- `patches/aurora-whole-pixel-viewport.patch`: keeps the scaled drawing area on whole pixels. Rounding
  made it 938.99994 pixels wide instead of 939, and Direct3D 12 then left the last column white.
- `tools/make_map.py`, `tools/find_functions.py`: build the function map.
- `tools/patch_dol.py`: turns off the HOME Menu and the direct hardware access that nothing answers.
- `tools/empty_pipeline_cache.py`: removes Mario Kart Wii's stored graphics pipelines.

## Worth knowing

`MKW_RESTRICT` must stay empty. With `__restrict`, clang keeps a stale condition register across
`stwcx.`, and the first shared pointer copy in the menus loops forever.
