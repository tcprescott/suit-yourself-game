#!/bin/bash
# board_browser.sh WII SDL OUT [--look]: builds board_browser.cpp and runs it, on Linux.
#   WII    a WiiCompiled folder that apply_patches.sh patched
#   SDL    a folder with SDL3's headers: its `include`
#   OUT    a folder for the program and the pictures; keep it between runs
#   --look only draws, with the boards of the real site, or of the one that a curl in PATH asks (see community_shot.sh)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); sdl=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3"); shift 3
ours=$here/../runtime; libs=$here/../../libs
[ -e "$out/build/CMakeCache.txt" ] || cmake -Wno-dev -S "$libs/community" -B "$out/build" -DCMAKE_BUILD_TYPE=Release > "$out/cmake.log"
cmake --build "$out/build" --target community -j "$(nproc)" >> "$out/cmake.log"
imgui=$(sed -n 's/^imgui_SOURCE_DIR:STATIC=//p' "$out/build/CMakeCache.txt"); imgui=${imgui:-$out/build/_deps/imgui-src}
flags=(-std=c++20 -O1 -g -DTARGET_PC -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I "$ours/include" -I "$ours/src/hle" -I "$libs/community" -I "$libs/community/include" -I "$libs/boardfile/include"
    -I "$libs/boardeditor/include" -isystem "$wii/runtime/include" -isystem "$wii/runtime/third_party/toml11" -isystem "$imgui" -isystem "$sdl")
objects=()
for file in "$here/board_browser.cpp" "$ours"/src/hle/{fs_board_browser,fs_letters,fs_panel_art,fs_picture_text}.cpp "$ours/src/fs_menu.cpp"; do
    object=$out/$(basename "$file" .cpp).o; objects+=("$object")
    if [ ! -e "$object" ] || [ -n "$(find "$file" "$ours/include" "$libs/community/include" "$here/menu_shot.cpp" -newer "$object" -print -quit)" ]; then
        clang++ "${flags[@]}" -c "$file" -o "$object" &
    fi
done
for job in $(jobs -p); do wait "$job"; done
b=$out/build
clang++ "${objects[@]}" -o "$out/board_browser" $(find "$b" -name libcommunity.a) $(find "$b" -name libboardeditor.a) $(find "$b" -name libcommunity_miniz.a) \
    $(find "$b" -name libboardsettings.a) $(find "$b" -name libboardfile.a) $(find "$b" -name libyaml-cpp.a) $(find "$b" -name libimgui.a) -lpthread
"$out/board_browser" "$out" "$@"
