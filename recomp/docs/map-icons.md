# Map icons

The small board map in a match shows our own icons, sharp at any resolution, with or without a texture pack. Colors and
meanings are the original's, with these changes:

- The bank is a building and the arcade a joystick, in every language. The original has a letter for each.
- Boom squares are red stars. The original gives them the same yellow star as boon squares.
- [Event squares](custom-boards.md#event-squares) are a purple "!".

The square where a one-way door leads to (type 0x22, "one-way alley end") has no icon, as in the original. The game reads past the
end of its picture for it and finds nothing to draw. Ours is black there, so these squares get an empty place in it instead.

The arrows and the players' dots on the map are still the game's.

## How it is made

- `runtime/src/fs_map_art.cpp`: every icon, as a few lines of SVG written for this project, and the picture that holds
  them all. [NanoSVG](https://github.com/memononen/nanosvg) (`runtime/third_party/nanosvg`) turns them into pixels.
- `runtime/src/fs_map_icons.cpp`: the game keeps the map's icons in one small picture, with a version for each language,
  for 4:3 and 16:9, and for boards more than 12 squares wide or high. This recognizes them by a hash of their contents and has
  Aurora draw ours, made for the size of the window. It wins over a texture pack's picture of the same icons.
- `runtime/src/hle/fs_event_squares.cpp`: calls it after the game chose each square's icon, for boom and event squares.
- `tests/map_icons.sh FILE.png [SCALE]` draws the whole picture without the game. Look at scale 1 too, which is what the
  original resolution shows.
