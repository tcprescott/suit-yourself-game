# miimaker

The Mii maker: a C++20 library drawn with [Dear ImGui](https://github.com/ocornut/imgui), on top of
[`mii`](../mii/README.md). It looks like the [board editor](../boardeditor/README.md) and shares its fonts and
drawing.

- `faces.h`: a plain face to start from, and random ones. It draws nothing.
- `maker.h`: the screen. The program it runs in draws the heads, saves the Miis and says which colors there are.

This library has no pictures of eyes, hair or other parts, and none may be added: they belong to Nintendo. The
game draws every head from the player's own disc (`recomp/runtime/src/hle/fs_mii_face.cpp`).

## Test

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build

This tests `faces.h`. The screen is built as part of the game.
