# Finding a board

Suit Yourself > Boards > "Find boards" lists the boards of the [community site](https://fortunestreetmodding.github.io) in
the game's own look. The same list opens before a match, from "Find a board" or "Get more boards" on the game's own "Choose a
Board" screen. There it also has the boards you can already play, including the original ones, and only those for the rules
you chose.

- Type to search names and makers; the list follows every letter
- The two choices beside it say what is shown (all, by rules, downloaded, with an update) and in which order
- The wheel, the arrow keys and a controller move through the list. Holding a key speeds up. A controller's shoulder
  buttons turn a page
- On a controller, go up to the search and press OK for letters on screen
- Right or OK leads to the board's buttons: Download, with or without its music, then "Play", or "Choose" before a match.
  "Play" goes to the start of Free Play, where you choose who plays. The board is then chosen in the list. The
  button names the rules that the board was made for, Easy or Standard. The game uses those until you are back at the main
  menu, which goes by the rules you chose yourself again
- Remove takes a second press

The [window](custom-boards.md) with the same list is still there, under Suit Yourself > Boards and in the menu bar.

The site is asked for a board's files only when you stay on it, for the picture, and nikkums.io for the size of its music.

## How it is made

- `runtime/src/hle/fs_board_browser.cpp`: the browser. As a screen it is one of ours in the game's menus with an empty
  button below the picture, like the [room browser](room-list.md). Over the game's list it is not a screen, because the
  game would forget who plays; it takes the buttons before the game sees them (`TakeButtons`)
- `runtime/src/hle/custom_boards.cpp` says what is in the game's list and puts the chosen board there
- `runtime/src/hle/fs_panel_art.cpp` draws the look of the game's options with ImGui, for any panel of ours over the
  picture: frame, rows, pills, buttons, search box, scroll bar
- `runtime/src/hle/fs_letters.cpp` is the letters on screen. Any panel can use them; they give back what
  `FsInput::TakeText` gives for a keyboard
- `libs/community` does the downloads
- `patches/55-board-browser.patch` draws it. Its number is after those whose lines it stands beside

What the site says comes from strangers. It is only drawn, never put in the game's own texts, which have commands in them.

`recomp/tests/board_browser.sh` runs all of it without the game, against a small made-up site, and draws pictures.
