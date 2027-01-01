#!/bin/bash
# slot_board.sh FILE.png BRRES OFFSET standard|easy [SEVENS CASH]: draws the prize board of Round the Blocks as a mod changes it. BRRES is
# the disc's game/langXX/mg_slot_XX.brres, and OFFSET where the pixels of the board's picture begin. Needs clang++ and ImageMagick.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
clang++ -std=c++20 -O1 -Wall -I "$here/../runtime/include" "$here/slot_board.cpp" "$here/../runtime/src/fs_slot_board_art.cpp" -o "$folder/board"
"$folder/board" "${@:2}" > "$folder/board.pam"
convert "$folder/board.pam" "$1"
