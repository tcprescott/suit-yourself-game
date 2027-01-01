#!/bin/bash
# map_icons.sh FILE.png [SCALE]: draws all icons of the board map into a picture. Needs clang++ and ImageMagick.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
clang++ -std=c++20 -O1 -I "$here/../runtime/include" "$here/map_icons.cpp" "$here/../runtime/src/fs_map_art.cpp" -o "$folder/icons"
"$folder/icons" "${2:-5}" > "$folder/icons.pam"
convert "$folder/icons.pam" "$1"
