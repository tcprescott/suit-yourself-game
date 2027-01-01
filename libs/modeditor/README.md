# modeditor

The mod editor: a C++17 library drawn with [Dear ImGui](https://github.com/ocornut/imgui). It lists the mods, edits
their [Luau](https://luau.org) scripts, marks lines with mistakes and hints while you type, and shows what a mod can change.

- `editor.h`: the whole interface. The program it runs in says which mods there are, checks a text a little at a time, and
  what to do after a save.
- `src/editor.cpp`: the screen. A file that another program changes meanwhile is read again, or the player is asked when
  there are changes on both sides.

## Build

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build

CMake downloads Dear ImGui and the text box unless the program that includes this already has them.

## Credits

The text box is [ImGuiColorTextEdit](https://github.com/goossens/ImGuiColorTextEdit) (MIT license). It is written for
Dear ImGui 1.92, so `CMakeLists.txt` changes four lines for the 1.91 that the game has. The font of the text is
[JetBrains Mono](https://github.com/JetBrains/JetBrainsMono), under the SIL Open Font License
([`assets/OFL.txt`](assets/OFL.txt)). New mods can start from the examples in [`scripting`](../scripting/README.md).
