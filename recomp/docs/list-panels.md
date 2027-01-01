# Lists with details

Some of our screens in the game's menus are a list on the left, with what the selected line says and does on the right:
[Mods](mods-menu.md), [Help and about](about.md), [Replays](match-log.md#replays),
Texture packs, [Your Miis](miis.md), [Tournament](tournaments.md), the keys and buttons under Options > Controls, and the choice of a board for a
preset or a room's entry in the list. They take the place of long stacks of big buttons. Short menus with a few clear
choices stay buttons, and so do all menus of the original game.

| | Keys and controller | Mouse |
| --- | --- | --- |
| Choose a line | up and down | point at it, or click it when it has several buttons |
| Use it | OK. With several buttons beside it, OK goes to them, and left goes back | click the line, its switch or a button |
| Another tab | left and right, or the buttons for "Next tab" | click it |
| The buttons below the list | down, past the last line | click one |
| A list that is longer than the panel | it follows | the wheel, or drag the bar beside it |

A button for something that can't be undone asks "Really ...?" on itself, and does it when it is pressed again.

## Making one

`runtime/include/fs_list_panel.h` has an example and explains each part. A screen says what its tabs, lines, texts and buttons are,
and is asked again in every frame, so there is nothing to refresh. `fs_own_about.cpp` and `fs_mods_menu.cpp` are the ones to
look at. Some hints:

- Keep the texts short: the panel has room for about ten lines beside a button. It writes longer texts a little smaller, and ends one in three dots if that isn't enough. `longTexts` gives
  them more of the width.
- Don't call `Say` or `Ask`: the panel is drawn over the game's message window. Put the answer into the texts of the line.
- Don't read files in `entries` without keeping what was read.

## How it is made

`runtime/src/hle/fs_list_panel.cpp` is a `Screen` of [our own menus](own-menus.md) with nothing but a title and a help line, drawn over with
`fs_panel_art.h`, like the room list. `patches/58-list-panel.patch` has it drawn. `FS_TEST_STATE` gets its words with their
places, so `tools/testloop` can click them as in the game's own menus.

`tests/list_panel.sh` runs most of these lists without the game, with keys and the mouse, and draws pictures in
English, French and Spanish. `tests/mods_menu.sh` does the same with the mods.
