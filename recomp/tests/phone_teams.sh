#!/bin/bash
# phone_teams.sh WII IMGUI OUT: plays two people on one seat, an audience that votes on what a mod asks, and teams in a
# chaos vote, also with 250 phones, with the real phone pages in a browser, the real room
# server and the real fs_party.cpp, but without the game. On Linux, with Node and Playwright.
#   WII    a WiiCompiled folder that setup.sh patched (SOURCE_ONLY=1 is enough)
#   IMGUI  Dear ImGui 1.91.9b
#   OUT    a folder for the programs and pictures; keep it between runs
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); imgui=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3")
ours=$here/../runtime; libs=$here/../../libs
flags=(-std=c++20 -O1 -g -DTARGET_PC -I "$ours/include" -I "$ours/src/hle" -I "$wii/runtime/include" -I "$libs/netplay/include" -I "$libs/party/include"
    -I "$libs/scripting/include" -DSCRIPTS="\"$libs/scripting/examples/\""
    -I "$wii/aurora-main/include" -isystem "$wii/runtime/third_party/toml11" -isystem "$imgui")
for lib in netplay party scripting; do
    cmake -S "$libs/$lib" -B "$out/$lib" -DCMAKE_BUILD_TYPE=Release > "$out/$lib.log"
    cmake --build "$out/$lib" -j "$(nproc)" >> "$out/$lib.log"
done
"$out/party/party_tests"
objects=()
for file in "$here/phone_teams.cpp" "$ours"/src/hle/fs_{party,audience,audience_vote,mod_memory}.cpp "$imgui"/imgui{,_draw,_tables,_widgets}.cpp; do
    object=$out/$(basename "$file" .cpp).o; objects+=("$object")
    if [ ! -e "$object" ] || [ -n "$(find "$file" "$ours/include" "$libs/party/include" "$libs/scripting/include" -newer "$object" -print -quit)" ]; then clang++ "${flags[@]}" -c "$file" -o "$object" & fi
done
for job in $(jobs -p); do wait "$job"; done
clang++ "${objects[@]}" "$out/netplay/libnetplay.a" "$out/party/libparty.a" "$out/scripting/libscripting.a" $(find "$out/scripting" -name "libLuau.*.a") $(find "$out/scripting" -name "libLuau.*.a") -lpthread -o "$out/phone_teams"
node "$here/phone_teams.mjs" "$out"
node "$here/phone_audience.mjs" "$out"
node "$here/phone_chaos.mjs" "$out"
node "$here/phone_crowd.mjs" "$out" --limits
