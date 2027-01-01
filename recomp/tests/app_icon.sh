#!/bin/bash
# app_icon.sh [FILE.png [SIZE]]: checks that the game draws the same icon as icon/icon.svg, and saves it. Needs clang++ and,
# to save it, ImageMagick.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
shapes() { grep -E '^ *</?(rect|path|g)\b' "$1"; }
diff <(shapes "$here/../icon/icon.svg") <(shapes "$here/../runtime/src/fs_app_icon.cpp")
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
clang++ -std=c++20 -O1 -Wall -Wextra -I "$here/../runtime/include" "$here/app_icon.cpp" "$here/../runtime/src/fs_app_icon.cpp" \
    "$here/../runtime/src/fs_map_art.cpp" -o "$folder/icon"
"$folder/icon" "${2:-256}" > "$folder/icon.pam"
if [ $# -gt 0 ]; then convert "$folder/icon.pam" "$1"; fi
echo "the icon is the same in both places"
