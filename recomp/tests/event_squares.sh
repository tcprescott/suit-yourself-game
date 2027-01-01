#!/bin/bash
# event_squares.sh FILE.png [SIZE]: draws the pictures of all event squares. Needs clang++ and ImageMagick.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
clang++ -std=c++20 -O1 -I "$here/../runtime/include" -I "$here/../../libs/boardfile/include" "$here/event_squares.cpp" \
    "$here/../runtime/src/"{fs_event_art,fs_icon_art,fs_map_art}.cpp -o "$folder/squares"
"$folder/squares" "${2:-128}" > "$folder/squares.pam"
convert "$folder/squares.pam" "$1"
