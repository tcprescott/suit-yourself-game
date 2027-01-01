# Keyboard, mouse and controller

| Input | Controller | What it does | Wii Remote |
| --- | --- | --- | --- |
| Arrows, WASD | D-pad, left stick | move | D-pad |
| Return, Space, Z, left click | A | choose, stop the die | A |
| Escape, Backspace, X, right click, the mouse's back button | B | go back | B |
| E, Q | RB, LB | next and previous shop, when choosing one on the board; next and previous tab or page | 1, 2 |
| Tab, middle click | Back | view the board, take off an item | Minus |
| R | X, Start | rules, stock info, edit data, restore to default | Plus |
| F | Y | "With friends", "Play alone", "Back to title screen" | 1 and B together |
| C | | show or hide the QR code for [phones](party-mode.md), in a match with friends | |
| Number keys | | type an amount | |

The controller's buttons are named as on an Xbox one. On a PlayStation controller they are in the same places: Cross is
A. On a Nintendo controller the button that says A is A.

Point at something to select it and click to choose it: menus, characters, boards and match settings before
a match; the kinds of tour, The Changing Room, the Costume Shop, and the clothes and colors in both; the turn menu, squares, amounts, venture cards, stock districts, players and what to build in it; and
the blocks and slimes in the arcade. To walk, click a square next to your piece. When you pick a shop on the
board, it stays selected while the camera slides to it, until you move the mouse. A click on the upper or lower
half of a digit turns it up or down. The wheel moves through menus and changes amounts. The button prompts at the
bottom of the screen can be clicked too.

The lists of records (venture cards, results and so on) have several pages, with green arrows beside the page's name. E and Q,
a controller's RB and LB, and a click on an arrow turn the page wherever the selection is. Left and right do too, as in the
original, but among the venture cards only while the page's name is selected. "With friends" is hidden on these pages, because it
takes the same button.

To change the keys, choose Options (the wrench) > Controls in the main menu, or press F10 and choose Options > Controls, or edit `[keys]` and `[controller_buttons]` in
`Config.toml` while the game is closed. A key is named by where it is on a US keyboard, so WASD stays in one place on other layouts.
Quit with Game > Exit or by closing the window.

The button pictures on screen follow what you used last: your own keys, your mouse buttons, your
controller's buttons by the names on it, or the Wii Remote's.
An action with nothing on the mouse or controller shows its key.

With more than one player on a computer, everyone shares its keyboard and mouse. A controller that took a place on the
screen "With friends" plays for that place only (see [party-mode.md](party-mode.md)); any other works on everyone's turn,
so players can pass one around. Set `FS_TRACE=1` to log each disc read.

## How it is made

- `runtime/src/fs_input.cpp`, `patches/keyboard-mouse.patch`: which key does what, and its settings.
- `runtime/src/hle/fs_mouse.cpp`: the mouse in the game's own screens. The game never uses the remote's
  pointer, so this finds what is under the mouse from the game's layouts and board, and selects it.
- `runtime/src/fs_icons.cpp`, `patches/button-icons.patch`: finds the game's button pictures by a hash of their
  contents and has Aurora draw others instead. `runtime/src/fs_icon_art.cpp` draws those from shapes; the names on
  each maker's controller are in `PadHint` in `fs_input.cpp`.
- `runtime/src/hle/fs_page_arrows.cpp`: turns the pages of the lists of records.
- `runtime/src/hle/fs_prompts.cpp`: prompts of ours at the bottom of the menus. They are the game's own, with our text and
  button, so use them rather than drawing one.
- `patches/aurora-mouse-position.patch`: takes black bars and stretching into account for the mouse.
