# Board editor

Tools > Board editor in the menu bar opens the editor in a window of its own. It needs only a mouse and keyboard. The game
plays on behind it, unless you choose Game > Pause. Boards are saved in the `boards` folder beside `Config.toml`, one folder
each, in the format that community boards use. To change a community board, put its unpacked folder there first.
Closing the editor or the game with unsaved changes asks about them.

## What it checks

The button at the bottom right says "Ready to play", or how much there is to fix or to check. It is up to date after every
change. Click it for the list, and a line in it to go to the square.

**To fix:** the match would stop, so "Test play" is off and the game leaves the board out of its list. You can still save it.

- a square that players can reach but not leave, also one that a switch leaves without paths under a player who stands there
- paths, lifts and Magmalice that lead to no square or to a wrong one, or more than four ways out of a square
- no shops, only one district under Standard Rules, more than eight shops in a district, or more than 128 squares
- an event square with a card that needs districts, on a board for Easy Rules. Card 97 is only to check, as it doesn't always stop
  the game
- layouts with different numbers of squares, or a switch that counts more layouts than there are

**To check:** the board plays, but probably not as you mean it to.

- no bank, a bank that players can't get to, or a part of the board without a way back to it
- a suit that is missing or that players can't get to, so that nobody is promoted
- squares that no way from the start leads to, that have no paths, or a back street or alley door that leads to itself
- a target that isn't above the starting cash, or one above 100,000
- a venture card that goes to a bank, take-a-break, boon or arcade square when the board has none, which can stop the game
- under Easy Rules, venture cards that need districts. The game leaves them out of the deck
- lifts or Magmalice on one of the original backgrounds that doesn't have them

The check follows paths, back streets, alley doors, lifts, cannons, switches and event squares. It doesn't count on the cards of
venture squares to take players anywhere.

## Test play

"Test play" saves the board and starts a match on it at once: you against three computer players, and you go first. The
editor stays open, so you can change the board during the match, quit from the match's menu, and test again. If a match is
already running, leave it first. A test match has no quick save, leaves records and unlocks alone, and runs without your
script mods.

## How it is made

- `runtime/src/board_editor.cpp`, `patches/board-editor.patch`: the board editor and its window. `setup.sh` copies
  `libs/boardeditor` and `libs/boardfile` into the build.
- `libs/boardfile/src/check.cpp`: what is wrong with a board, for the editor and for the game's list. `check_ways.cpp` walks
  the board through all of its layouts, and `check_settings.cpp` looks at the settings.
- `runtime/src/hle/fs_test_play.cpp`: "Test play". The board and rules go through `fs_match_setup.h`, the players and the
  way into the match through `fs_match_entry.h`.
