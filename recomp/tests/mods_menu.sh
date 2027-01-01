#!/bin/bash
# mods_menu.sh WII IMGUI SDL OUT: builds mods_menu.cpp and runs it, on Linux.
#   WII    a WiiCompiled folder that apply_patches.sh patched
#   IMGUI  Dear ImGui 1.91.9b with docking: its tag v1.91.9b-docking
#   SDL    a folder with SDL3's headers: its `include`
#   OUT    a folder for the program and the pictures; keep it between runs
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); imgui=$(realpath "$2"); sdl=$(realpath "$3"); mkdir -p "$4"; out=$(realpath "$4")
ours=$here/../runtime; libs=$here/../../libs
flags=(-std=c++20 -O1 -g -DTARGET_PC -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I "$ours/include" -I "$ours/src/hle" -I "$libs/scripting/include"
    -I "$libs/boardeditor" -isystem "$wii/runtime/include" -isystem "$imgui" -isystem "$sdl")
# The scripts of the built-in mods, as libs/scripting/CMakeLists.txt puts them into the program.
{
    echo '#include "scripting/builtin.h"'
    echo 'namespace scripting { const std::vector<BuiltIn>& builtIn() { static const std::vector<BuiltIn> all = {'
    for file in "$libs"/scripting/builtin/*.luau; do echo "{\"$(basename "$file" .luau)\", \"\"},"; done
    echo '}; return all; } }'
} > "$out/builtin.cpp"
objects=()
for file in "$here/mods_menu.cpp" "$out/builtin.cpp" "$ours"/src/hle/{fs_mods_menu,fs_list_panel,fs_builtin_mods,fs_panel_art,fs_picture_text}.cpp "$ours/src/fs_menu.cpp" "$imgui"/imgui{,_draw,_tables,_widgets}.cpp; do
    object=$out/$(basename "$file" .cpp).o; objects+=("$object")
    if [ ! -e "$object" ] || [ -n "$(find "$file" "$ours/include" "$here/menu_shot.cpp" -newer "$object" -print -quit)" ]; then
        clang++ "${flags[@]}" -c "$file" -o "$object" &
    fi
done
for job in $(jobs -p); do wait "$job"; done
clang++ "${objects[@]}" -lpthread -o "$out/mods_menu"
"$out/mods_menu" "$out"
