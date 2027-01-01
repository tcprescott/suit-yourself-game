# Menu bar

In a window, the menu bar is always above the game's picture. In full screen it is hidden: move the mouse to the top of
the screen to see it. It works like any menu in Windows, with the mouse, or F10 and then the arrow keys, Enter, Esc and the
underlined letters. The game gets no input while a menu is open. On a Mac the same menus are in the menu bar at the top of
the screen instead, and F10 also shows them in the window.

What the menus open gets a window of its own, beside the game, which plays on. Game > Pause stops the game and its sound
until you choose it again. Only the Mii maker opens inside the game's window.

| Menu | What is in it |
| --- | --- |
| Game | phones, boards, your Miis; who plays each seat, who watches, quick chat, Pause, Stop waiting (online); Exit |
| View | full screen, resolution, frame rate, aspect ratio, texture packs, the FPS counter |
| Options | the speed of the game, unlocking everything, character chat, mute, and the settings for controls, graphics and sound |
| Tools | the board editor, the mods and the mod editor, the match log with its replays, the test menu |
| Help | reporting a problem, newer versions, the folder with your settings, saves, boards and mods; the online agreement, the privacy policy, the version |

## How it is made

- `runtime/src/fs_game_hold.cpp`: stops the game for Pause and the Mii maker.
- `runtime/src/fs_menu_items.cpp`: what is in the menu bar, once for every system. Add new entries there: usually one
  line with `Window("&Name", "Title", Feature::DrawSettings)`, and no patch. The window is as big as its page. A page
  that should fill a window that players can resize gets a size too, as `FsDownloads::DrawBoards` does.
- `runtime/src/fs_menu.cpp`, `patches/menu-bar.patch`: draws the menu bar and its windows. It uses the font of
  Windows' own menus when there is one. `runtime/src/fs_menu_mac.mm` makes the menu bar of macOS from the same items.
- `runtime/src/fs_menu_place.cpp`, `patches/50-menu-room.patch`, `patches/50-aurora-menu-room.patch`: keep the bar in sight,
  and make room for it above the picture. The window gets taller by the bar, and `Config.toml` has its size without it.
- `tests/menu_shot.cpp` tries the bar without the game and saves pictures of it.
