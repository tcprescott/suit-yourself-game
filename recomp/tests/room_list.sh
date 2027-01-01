#!/bin/bash
# room_list.sh WII IMGUI SDL OUT: builds room_list.cpp and runs it, on Linux.
#   WII    a WiiCompiled folder that setup.sh patched (SOURCE_ONLY=1 is enough)
#   IMGUI  Dear ImGui 1.91.9b
#   SDL    a folder with SDL3's headers: its `include`
#   OUT    a folder for the program and the picture; keep it between runs
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); imgui=$(realpath "$2"); sdl=$(realpath "$3"); mkdir -p "$4"; out=$(realpath "$4")
ours=$here/../runtime; libs=$here/../../libs
flags=(-std=c++20 -O1 -g -DTARGET_PC -I "$ours/include" -I "$ours/src/hle" -I "$wii/runtime/include" -I "$libs/netplay/include"
    -I "$libs/matchsetup/include" -I "$libs/boardfile/include" -I "$libs/boardeditor/include" -I "$libs/boardeditor" -I "$libs/scripting/include"
    -I "$wii/aurora-main/include"
    -isystem "$wii/runtime/third_party/toml11" -isystem "$imgui" -isystem "$sdl")
cmake -S "$libs/netplay" -B "$out/netplay" -DCMAKE_BUILD_TYPE=Release > "$out/cmake.log"
cmake --build "$out/netplay" --target netplay -j "$(nproc)" >> "$out/cmake.log"
objects=()
for file in "$here/room_list.cpp" "$ours"/src/hle/{fs_picture_text,fs_panel_art,fs_room_browser,fs_online_listing,fs_invitation,fs_online_menu,fs_online_room,fs_quick_chat}.cpp \
    "$ours"/src/{fs_menu,fs_match_lines,fs_online_return}.cpp "$imgui"/imgui{,_draw,_tables,_widgets}.cpp; do
    object=$out/$(basename "$file" .cpp).o; objects+=("$object")
    if [ ! -e "$object" ] || [ -n "$(find "$file" "$ours/include" "$here"/{menu_shot.cpp,menu_rows.h,no_memory.h,no_watchers.h} -newer "$object" -print -quit)" ]; then
        clang++ "${flags[@]}" -c "$file" -o "$object" &
    fi
done
for job in $(jobs -p); do wait "$job"; done
clang++ "${objects[@]}" "$out/netplay/libnetplay.a" -no-pie -static -lpthread -o "$out/room_list"
export XDG_DATA_HOME="$out/data"    # the settings
rm -rf "$out/data"; mkdir -p "$out/data"
"$out/room_list" "$out/room_list.ppm"
