#!/bin/bash
# statistics.sh WII SDL OUT: builds statistics.cpp and runs it, on Linux.
#   WII    a WiiCompiled folder that apply_patches.sh patched
#   SDL    a folder with SDL3's headers: its `include`
#   OUT    a folder for the program and the pictures; keep it between runs
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); sdl=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3")
ours=$here/../runtime; libs=$here/../../libs
# Only for Dear ImGui.
[ -e "$out/build/CMakeCache.txt" ] || cmake -Wno-dev -S "$libs/community" -B "$out/build" -DCMAKE_BUILD_TYPE=Release > "$out/cmake.log"
cmake --build "$out/build" --target imgui -j "$(nproc)" >> "$out/cmake.log"
imgui=$(sed -n 's/^imgui_SOURCE_DIR:STATIC=//p' "$out/build/CMakeCache.txt"); imgui=${imgui:-$out/build/_deps/imgui-src}
flags=(-std=c++20 -O1 -g -DTARGET_PC -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I "$ours/include" -I "$ours/src/hle"
    -I "$libs/community" -I "$libs/boardfile/include" -I "$libs/boardeditor/include" -isystem "$wii/runtime/include" -isystem "$wii/runtime/third_party/toml11" -isystem "$imgui" -isystem "$sdl")
objects=()
for file in "$here/statistics.cpp" "$ours"/src/hle/{fs_statistics_page,fs_panel_art,fs_picture_text}.cpp "$ours"/src/{fs_statistics,fs_menu}.cpp; do
    object=$out/$(basename "$(dirname "$file")")-$(basename "$file" .cpp).o; objects+=("$object")
    if [ ! -e "$object" ] || [ -n "$(find "$file" "$ours/include" "$here"/{menu_shot.cpp,no_memory.h} -newer "$object" -print -quit)" ]; then
        clang++ "${flags[@]}" -c "$file" -o "$object" &
    fi
done
for job in $(jobs -p); do wait "$job"; done
clang++ "${objects[@]}" -o "$out/statistics" $(find "$out/build" -name libimgui.a) -lpthread
"$out/statistics" "$out"
