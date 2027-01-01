# The window, its icon and the windows beside it

## How it is made

- `patches/window-name.patch`, `runtime/src/fs_window_icon.cpp`: the name "Suit Yourself" on the window, the menu bar
  and messages, and our icon on the window, taskbar and Dock. The program is still called `WiiCompiled`, as are its folders.
- `icon/icon.svg`: our icon, four suits in the spirit of the game's Suit Yourself card but drawn for this project.
  `runtime/src/fs_app_icon.cpp` has the same shapes and draws them at any size; `tests/app_icon.sh` compares the two. The files
  in `runtime/resources/` are the SVG at each size, for the program file and the installers; `WiiCompiled.rc` also has the name
  that Windows shows for the program, and `Info.plist` is built into the Mac's program so that macOS shows it too.
- `patches/50-window-size.patch`, `patches/50-aurora-window-size.patch`: the first start opens the window in the middle
  of the main screen, at 80% of the space beside the taskbar or Dock and in the picture's shape. After that its size
  and place are kept in `Config.toml` (`window_width` and so on), unless they no longer fit on the screen. A saved 854x480
  or 640x480 counts as a first start, because earlier versions saved that by themselves.
- `patches/mac-app.patch`: makes `Suit Yourself.app` on a Mac, and lets the program in it find the files beside the app.
- `runtime/src/tool_window.cpp`, `patches/own-windows.patch`, `patches/aurora-own-windows.patch`: the windows beside the
  game. Each has its own SDL window, renderer and Dear ImGui context, all on the game's thread, while Aurora's render
  thread keeps the game's context. Pictures from `aurora_imgui_add_texture` belong to the game's window and can't be
  drawn in these. `runtime/src/fs_menu_window.cpp` puts everything that `FsMenu::OpenWindow` opens in one.
- `patches/aurora-imgui-scale.patch`: lets the editor and the menu bar reach the window's last column and row.
