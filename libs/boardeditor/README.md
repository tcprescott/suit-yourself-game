# boardeditor

The in-game board editor: a C++17 library drawn with
[Dear ImGui](https://github.com/ocornut/imgui), on top of [`boardfile`](../boardfile/README.md).

- `document.h`: the board being edited, with undo. It draws nothing. Squares next to each other
  connect by themselves; a square whose turns were changed by hand keeps them.
- `editor.h`: the screen. The program it runs in says where boards are saved and how to start a match.
- `src/art.cpp`: every picture, drawn from shapes. Nothing comes from the game or from Fortune Avenue's
  square pictures, and nothing from them may be added.

## Build

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build

CMake downloads Dear ImGui and yaml-cpp unless the program that includes this already has them.

`editorshot` runs the editor without a window or graphics card, follows a script of mouse and keyboard
steps, and saves pictures:

    editorshot --board path/to/board.yaml click:909,393 shot:picture.ppm

## Credits

The formula for a shop's usual price is [Fortune Avenue](https://github.com/FortuneStreetModding/fortune-avenue-qt)'s
(GPL-3.0). The font is [Inter](https://github.com/rsms/inter), under the SIL Open Font License
([`assets/OFL.txt`](assets/OFL.txt)).
