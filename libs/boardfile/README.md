# boardfile

A small C++17 library that reads, checks and writes Fortune Street board
layouts (`.frb` files) and the `.yaml` settings files that come with community
boards, and does an editor's work on them. The board loader, browser and editor can all use it. The name
is a placeholder.

It contains no Nintendo code or data, and no community boards.

## Build

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build

To use it from another CMake project, call `add_subdirectory(boardfile)` and link
one of these:

- `boardfile`: the `.frb` code. It has no dependencies.
- `boardsettings`: the above, plus reading and writing the settings. It needs
  [yaml-cpp](https://github.com/jbeder/yaml-cpp) (MIT license), which CMake
  downloads if it isn't installed. Set `BOARDFILE_SETTINGS=OFF` to leave it out.

## Use

```cpp
#include "boardfile/check.h"
#include "boardfile/io.h"

boardfile::ReadResult r = boardfile::readBoardFile("board.frb");
if (!r.board) { /* show r.error */ }

for (const boardfile::Issue& issue : boardfile::checkBoard(*r.board)) {
    // issue.severity, issue.square, issue.message
}

r.board->squares[0].x += 64;
std::string error = boardfile::writeBoardFile(*r.board, "board.frb");
```

A board with switch squares has one file per switch state. Pass them all to
`checkBoard`, in order, because some limits apply to the set.

`checkBoard` takes the limits of the game it should run in:
`Limits::originalGame()` (the default) or `Limits::csmm()` for discs built with
the community's CSMM tool. Call `.withBigBoardFixes()` on either if the game also
has the FortuneStreetFixes mods for big boards. Suit Yourself takes both together
(`CustomBoards::GameLimits`), for its board list and its board editor.

### Community boards

`loadPackage` takes a board's folder and reads the settings and every layout:

```cpp
#include "boardfile/settings.h"

boardfile::PackageResult p = boardfile::loadPackage("boards/AeosIsland");
if (!p.ok()) { /* show p.issues */ }
const std::string& name = boardfile::textFor(p.settings->name, "en");
auto issues = boardfile::checkBoard(p.layouts, limits, p.settings->rules);
```

Boards come from strangers, so the reader only accepts file names made of
letters, digits, `_` and `-`, and only `http` and `https` addresses. It doesn't
download anything. Whether a custom background, icon or music file is present is
up to the caller, since those usually come from a separate download. `media.h` looks
such a music or background file over before the game gets it.

If the settings and the board file disagree on cash, salary or dice, the board
file counts, as in the community's CSMM tool. The target amount comes from the
settings.

### Editing

- `autopath.h`: works out which squares connect from where they are.
- `shops.h`: the kinds of shop, and choosing one for each shop on a board.
- `edit.h`: removes and renumbers squares, and keeps everything that points at them right.
- `savePackage` in `settings.h`: saves a board so that `loadPackage` can read it.
  Comments in the old `.yaml` file and settings we don't know are lost.

## Command line

    boardtool info board.frb
    boardtool check [--csmm] [--big] [--easy] [--all] layout1.frb [layout2.frb ...]
    boardtool package [--csmm] [--big] [--all] path/to/_maps/*/
    boardtool roundtrip *.frb

The `package` line above checks all the community boards at once, given a copy of
[their repository](https://github.com/FortuneStreetModding/fortunestreetmodding.github.io).

## Credits

`autopath` and `shops`, including the list of shops, come from
[Fortune Avenue](https://github.com/FortuneStreetModding/fortune-avenue-qt) by
its contributors (GPL-3.0, at commit `b866276`). Each file says what changed.
On the 1,485 layouts in the community's repository they give the same result as
Fortune Avenue, except on 24 of 107,238 squares that have more neighbors than
the game can connect, where both make their own choice of 4.

## Not covered

- Looping radius, music and other custom files: they are read, not checked.
