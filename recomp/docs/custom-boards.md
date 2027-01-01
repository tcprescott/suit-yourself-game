# Custom boards

Suit Yourself > Boards > "Find boards" lists the boards of the [community site](https://fortunestreetmodding.github.io), and
so does "Find a board" on the game's own list before a match: see [Finding a board](board-browser.md). Game > Boards in the
menu bar has them in a window. Choose a board to see it, then Download. It can bring its music and background too.
Downloads use the system's `curl`, which Windows and macOS have; on Linux, install it if it is missing.

The window also works with the arrow keys: right goes from the list to the board's buttons, left goes back. When the
game's own screens open it (`FsDownloads::OpenBoards()`), a controller works in it too, B goes back and closes it, and
the game gets no input while the window is in front.

You can also put a board there yourself. Put a community board's unpacked folder, with its `.yaml` and `.frb` files, in
the `boards` folder beside `Config.toml`. It appears after the original boards in the Free Play list for the rules it was
made for. The game looks again every time it opens that list, and reads the board again when a match starts. "Your boards"
in the same window lists the boards that were left out, and why.

What works: up to 128 squares, eight shops in a district, 255 layouts with any number of points that they turn around, event squares, and the board's name, description, theme, target amount, ready cash, venture
cards, wrapping around, music and background, and the other rules that community boards ask for: districts of one or two
shops, changed shop and stock prices, a die on what a shop charges, and names for shops and districts.

## Event squares

The one kind of square that community boards add to the original ones. Stopping there plays a venture card that the board's
maker chose, always the same one. The square shows what the card is about, in our own art:

| Symbol | The card |
| --- | --- |
| Coins | wins or takes gold |
| Pin | warps players |
| Die | rolls again, moves on, or changes how players move |
| Shop | grows, buys, sells or closes shops |
| Rising arrow | is about stocks |
| Four suits | gives or sells suits |
| Joystick | plays an arcade game |
| Card with a "!" | does something else, such as bringing a goodybag |

The square is purple, or red when the card always costs the player something. Its description during a match has the card's
full text. On the small map, all event squares are a purple "!".

## Districts of three shops

On every community board, a district of three shops follows the numbers of Custom Street Map Manager (CSMM), the tool that
puts these boards into the Wii game. The original's boards keep the original's numbers.

| Shops you own | Prices, original | Prices, community boards | Limit for investing, original | Limit for investing, community boards |
| --- | --- | --- | --- | --- |
| 1 of 3 | x1 | x1 | x2 | x1.5 |
| 2 of 3 | x2 | x1.5 | x3 | x2.25 |
| 3 of 3 | x3.75 | x3.75 | x6 | x6 |

## What doesn't work yet

Custom Street World Tour and Custom Street Map Manager (CSMM) can do more than Suit Yourself.

Boards that play, but not quite as their makers meant:

- A board's own icon isn't shown. It gets the icon of an original board, by its background or theme.
- The opponents, bankruptcy limit and starting cash that a board sets for Tour mode are ignored. Its opponents are those of
  an original board.
- The picture behind the turn order is that of an original board.
- On a board for Easy Rules, venture cards 16, 21, 31, 32, 37, 41, 42, 48, 49, 60, 63, 64 and 97 are left out of the deck, even
  if the board asks for them. They need districts, which Easy Rules don't have, and can stop the game.
  If no card is left, the game's own deck is used.

Boards that are left out of the list, because the game would stop or go wrong on them:

- more than 128 squares, or a path to a square that doesn't exist
- more than eight shops in a district
- no shops, or under Standard Rules only one district
- a square that players can reach but not leave, also when a switch leaves it without paths
- under Easy Rules, an event square with a card that needs districts, except card 97, which only sometimes stops the game
- lift or Magmalice squares on a background without that lift or Magmalice

Not part of Suit Yourself: World Tour's changes to the game's own graphics (its colors come as a [built-in mod](built-in-mods.md)), its patched game program and patches
for it, and playing online with World Tour players over Wiimmfi. World Tour's disc file can't be used for the setup either.

## Music and backgrounds

Many boards name music and a background that are not on the disc. A download fetches them too, unless the player leaves
them out. Their size and the site that they come from are shown first: music is often 30 MB and more. By hand, put the
files in the board's folder, beside its `.yaml`, under the names that it uses.

- Music: one `.brstm` for each track. A track replaces the music on the board, or that of one moment such as the
  venture cards, the stock market or a promotion. With a track for each layout, the music changes with the layout.
- Background: a `.cmpres` and a `.scene` with the same name. The picture behind the turn order is still that of an
  original board.

Files are looked at when a match starts. One that is missing or damaged is left out, and the log says why; the board
then plays with the original music or background. These files don't belong in this repository or in a build: they state
no terms, and some of the music comes from other games.

A board without a background that works gets the one whose name its own starts with, or Yoshi's Island or Castle
Trodain by theme. Its opponents, difficulty and district names come from the same original board. Nothing about a custom
board is written to your records. A quick save works while the board is in the folder and its layouts are unchanged; it
waits if you take the board away.

## How it is made

- `runtime/src/hle/fs_event_squares.cpp`, `runtime/src/fs_event_art.cpp`: event squares, see above. The game has their
  type but doesn't use it. The pictures are SVG written for this project, and `tests/event_squares.sh FILE.png` draws them
  all without the game. `libs/boardfile/include/boardfile/event_cards.h` says what each card is about, for the board
  editor too. `runtime/include/fs_guest.h` has what board features share.
- `runtime/src/hle/fs_board_layouts.cpp`, `fs_board_rules.cpp`, `fs_board_names.cpp`: what community boards ask for
  beyond the original game. That is any number of layouts, districts of one or two shops, changed shop and stock
  prices, a die on what a shop charges, and names for shops and districts. They do nothing on the original boards.
- `runtime/src/hle/fs_big_boards.cpp`, `fs_big_saves.cpp`, `fs_district_overview.cpp`: boards larger than the original
  ones, which have at most 86 squares and six shops in a district. The game has room for 128 squares, but the small map,
  the objects on the board, quick saves, the overview of the districts and the computer players' search for a way had
  less. The squares of a quick save are packed to fit into its place in the save file. Most of these limits are known from
  [FortuneStreetFixes](https://github.com/BoIitos/FortuneStreetFixes); the solutions here are our own.
- `runtime/src/hle/custom_boards.cpp`, `patches/custom-boards.patch`: custom boards in the game's own list. The meaning
  of the game's board tables, its music numbers and default venture cards come from
  [CSMM](https://github.com/FortuneStreetModding/csmm-qt) by its contributors (GPL-3.0).
- `runtime/src/hle/fs_board_media.cpp`, `patches/board-media.patch`: a custom board's own music and background. A few
  extra files on the disc change their contents and size, and tracks get sound numbers that the disc's sound archive
  doesn't use. Which sound each use stands for also comes from CSMM.

`tools/testloop/bigboards.py FOLDER` makes large boards of our own, and `cpu.py --boards FOLDER --jump "Big Grid, ..."` lets
computer players play them. With `FS_TEST_BIG_BOARDS=1` the log compares our count of the squares to the bank with the
game's, on any board.
