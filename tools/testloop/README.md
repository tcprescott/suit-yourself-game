# Test loop

Builds any version of the recomp on Linux without a graphics card, plays it from startup into a Free Play match
with scripted buttons, compares it with the original game in Dolphin, and writes a report of what broke.

    tools/testloop/run.py origin/main                      # one version
    tools/testloop/run.py origin/main+origin/some-fix      # a fix merged into main, before it is merged
    tools/testloop/run.py origin/main --turns 0            # stop when the match starts
    tools/testloop/run.py origin/main --mods FOLDER        # with the .luau mods in a folder
    tools/testloop/run.py origin/main --boards FOLDER      # with custom boards in the list
    tools/testloop/run.py origin/main --opening            # the opening with nothing cached

The exit code is 0 for no new failures, 1 when something new broke, and 2 when the loop itself could not run.

## What it checks

- The game reaches each checkpoint, and does not stop, freeze or get stuck. Each player takes `--turns` turns.
- The log has no graphics or runtime errors.
- Seven menu screens look like the original's. `pictures.json` holds how much of each may differ, in percent.
- When the first turn begins, the squares, districts, target and starting cash are the same as the original's.
- The match log adds up: what every event changed leads to the cash and levels that the game shows at the next turn.
  The log is always on here. It is in the run's `game/WiiCompiled/match-logs`.
- `--opening`: no frame of the opening shows a leftover small copy of itself, and how long shaders held it up.

Failures have names that stay the same from run to run. One listed in `known.json`, as
`{"name": "REGEX", "note": "why, or where it is being fixed"}`, is reported but does not fail the run.

When something breaks, the loop also plays the tag `baseline-unmodified`: the port and its bug fixes, from before any
gameplay or control changes. A failure the baseline has too is listed as already known, so what is left came with a
later change. `--baseline REF` compares with another version, and `--baseline ""` with none. Fetch tags first.

It does not check sound, dice, or whether a whole match plays out as in the original. Software graphics cannot
show faults that belong to a real graphics card or to Direct3D and Metal.

## Changing seats during a match

    tools/testloop/seats.py FOLDER swaps two once concede leave menu friends offers    # FOLDER is what build.sh printed
    tools/testloop/jumps.py FOLDER matches squares cards arcade moments computers ends    # every jump of the test menu

Hands seats to the computer and back at random moments, lets it make single decisions, and concedes. It fails when a
match gets stuck, a seat does not change hands, the wrong player wins, or the match log does not add up. `--seed` gives
other moments, and `--display :62` lets a second one run beside it.

## Gathering the shader list

    tools/testloop/tour.py origin/main                     # the menus and every board; takes some hours
    tools/testloop/tour.py origin/main --stops 5,12 --display :51     # some boards, beside another tour

Plays each board for a few turns with different characters, turns most squares into special ones so that their
effects and minigames are seen, then ends the match. Every shader met goes into `shaders.db` in the work folder,
and each stop prints how many were new. Most of a board's own shaders are met as its match starts, so
`--turns 4 --no-results` covers the remaining boards in less than half the time once a few have been played in full.
`recomp/docs/shaders.md` says how to use the list.

## Measuring how much of the game's code has run

    tools/testloop/coverage.py build origin/main           # a copy that records what runs; prints its folder
    FS_COVERAGE=loop.cov FOLDER/build/WiiCompiled ...      # play it, by hand or by script; repeat with other names
    tools/testloop/coverage.py report FOLDER *.cov         # how much ran, by area, and the largest classes that never did

Small functions that the translator copies into their callers are counted too. Code that ran is not code that was
checked: this shows what no test has touched. `--lists DIR` writes the address of every function that ran.

## Set up (Ubuntu 24.04)

    apt install dotnet-sdk-8.0 clang lld cmake ninja-build rsync xvfb xdotool imagemagick mesa-vulkan-drivers \
        libgl1-mesa-dri libbluetooth3 libevdev2 libasound2-dev libpulse-dev libx11-dev libxext-dev libxrandr-dev \
        libxcursor-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libgl-dev libegl-dev libvulkan-dev \
        libcurl4-openssl-dev libssl-dev
    pip install numpy opencv-python-headless

The work folder (`~/testloop`, or `--work DIR`) needs your own copy of the game, USA version:

| In the work folder | What it is |
| --- | --- |
| `game.rvz` | the disc image, for Dolphin |
| `disc/` | the same disc extracted (`nodtool extract game.rvz disc`), for the recomp |
| `dolphin/dolphin/` | Dolphin for Linux without a window; see `tools/dolphin` |
| `save/Wii/` | a save with one profile, as Dolphin stores it |

The first build takes about 10 minutes on 4 cores, and later ones compile only what changed. The original is
played once, which also takes about 10 minutes, and kept in `reference/`.

Everything in the work folder is made from the disc. Never commit or share it.

## Files

- `run.py`: the whole loop. `build.sh`: only the build.
- `play.py`: the route and the checkpoints. `games.py`: starts either game, presses buttons, reads its memory.
- `matchlog.py`: adds up a match log, also one from your own game. `logscan.py`: finds errors in the program's log. `glitch.py`: finds leftover copies of the picture.
- `features.py`: every venture card, auctions, bankruptcy, a whole match of computer players, mods that change in a match, own boards with several layouts, replays and Tour mode.
- `tour.py`: gathers the shader list. `coverage.py`: measures how much of the game's code has run.
