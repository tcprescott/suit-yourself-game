# Our own entries in the game's menus

The main menu has a sixth round button, with the Suit Yourself card, for what the original game doesn't have. It opens
screens made of the game's own buttons, title bar, help line and message window.

To add an entry or a screen, edit `runtime/src/hle/fs_own_screens.cpp`. `runtime/include/fs_game_menu.h` has the parts:

- a `Screen` is a title and a list of buttons. Six fit; a longer list scrolls; a button is a label, a help text and what to do when it is chosen
- `Open`, `Back` and `Leave` go to another screen, back, or to one of the game's own
- `Say` and `Ask` show a message, or a question with Yes and No, in the game's message window
- `Words` picks the English, French or Spanish text
- a screen's `Field` is a line that the player types with the keyboard or pastes, such as a code or a name; `FsInput::CopyText` copies one. There is no way to type with a controller yet
- `each` runs every frame, and `Refresh` shows new labels, for screens that follow something, such as who is in a room

## Settings

The wrench in the main menu opens a panel with tabs: graphics, sound, speed, match and controls. The game's original
options are among them: its game speed is "Pace of play", and its chat speed, music and sound effects kept their names.
The others are the settings of the menu bar, so a change in one shows in the other. `runtime/src/hle/fs_own_settings.cpp`
has them all, and `fs_original_options.cpp` reads, changes and saves the original's.

## Panels

A screen with `panel = true` shows rows in the frame of the game's own options instead of a list of buttons, with every
choice in sight. A row is a button made by one of these:

- `Choice`: up to five choices side by side; `Switch` is one with Off and On
- `Amount`: a value between a minus and a plus
- `Slider`: a bar from 0 to 100
- `Link`: opens another screen
- `Info`: something to read, such as who is in the room; OK or a click can still do something, such as copy a code
- `Typed`: a line to type in its place. OK or a click begins; Enter, another row or a click elsewhere ends it, and Back
  puts the old text back. Letters and E, W, S and so on are text meanwhile, not buttons

Left and right change the selected row, OK goes to the next choice, and the mouse clicks a choice, the minus and plus, or
a place on the bar, which can also be dragged. A panel has room for six rows, and for up to two ordinary buttons below
them, such as "Save". Set `slots` when rows come and go, so that the others stay where they are. `aside` keeps the left
side of the panel free for a drawing; "With friends" has its QR code there.

A panel with a `field` has that line as its first row and takes letters at once, for a screen that is only for typing.

`tabs` lists the screens that share a panel, up to five. The keys and buttons for One and Two go to the next and the
previous tab, and a click opens one. The prompts "Next tab" and "Previous tab" say so. The tab under the mouse gets a little
larger and its name yellow, but it stays blue, because the open one is orange. Each tab is a `Screen` of its own with the same `tabs` and `heading`; the heading is
the title that stays while the tabs change. "With friends" is hidden meanwhile, because it takes the same button.

## Lists with details

A list whose lines have something to read beside them, or more than one thing to do, is a [panel of its own](list-panels.md).

## Boards, texture packs, mods, replays and Miis

The Suit Yourself screen leads to them (texture packs are under Graphics). They use the same code as the windows of the
menu bar, so a download that was started in one shows in the other.

- Boards: a [list to search](board-browser.md), with pictures, where boards can be downloaded, played, updated and
  removed. The board editor is a window, and there is a window with the same list.
- Mods: a [panel](mods-menu.md) with a switch for each. A mod that is off stays in the folder; `Config.toml` has the names of those that are off
  (`off` in `[mods]`).
- Replays: a [list](list-panels.md) with who played, the rules and how it ended. OK starts the match at once, and the button below turns the
  [match log](match-log.md) on or off.
- Texture packs: a [list](list-panels.md) with what each pack is, where it can be downloaded, used and removed.
- Miis: the list, the Mii maker, and adding from a file or from Dolphin.

## Long lists

Six buttons fit on a screen, and ten lines in the list during a match. A longer list scrolls: up and down move it when
the selection is at its edge, left and right move it six buttons at a time, and the wheel and the bar beside it work with
the mouse. The bar goes away while a message or question is open. Going past the end leads back to the start. Every `Screen` gets this by itself.

Try to do without it: a menu whose entries are always the same should fit, by putting what belongs together on a panel or
a screen of its own.

## During a match

"Other" in the turn menu has a line "Suit Yourself", with pause, match speed, volume, mute and full screen. It is a
`Screen` too (`FsOwnScreens::InMatch`), shown as lines in the game's own menu window, and can open others.

What is done there is no decision of the match. The game's menus send every press to the other computers and the match
log, so `fs_game_menu_match.cpp` reads the buttons itself, and keeps the window's own code from seeing them. For
everyone else the player is still looking at "Other". Only a person at this computer gets the line. When the computer
takes the seat over meanwhile, the list closes and "Other" opens again, which the computer knows how to leave.

## Where things go

What a player does as part of playing belongs here. Tools such as the board editor keep a window of their own.

## How it is made

- `runtime/src/hle/fs_game_menu.cpp`, `fs_own_screens.cpp`: screens and buttons of our own in the game's menus. The
  first file is how it is done, the second is what there is.
- `fs_game_menu_scroll.cpp`: the bar beside a long list.
- `fs_game_menu_panel.cpp`: panels, their rows and tabs. `fs_game_menu_parts.h` is what these files share.
- `fs_own_settings.cpp`: the settings. `fs_own_library.cpp`: boards and mods. `fs_own_packs.cpp`: texture packs.
  `fs_own_replays.cpp`: replays.
  `fs_own_miis.cpp`: Miis. `fs_game_menu_match.cpp`: screens during a match.
- `patches/52-volume.patch`: lets the settings read and change the volume.
