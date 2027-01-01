#!/usr/bin/env bash
# Runs the small tests in tests/unit. They need a C++ compiler, but neither the game nor WiiCompiled.
#   recomp/tests/unit.sh [--keep FOLDER] [NAME...]
# Each file there is a program of its own that returns 0 when all is well, and is found by itself. A line "// With: FILE..."
# names the files of ours that it tries, from the top folder.
set -euo pipefail
cd "$(dirname "$0")/../.."

if [ "${1:-}" = --keep ]; then
  programs=$2
  shift 2
  mkdir -p "$programs"
else
  programs=$(mktemp -d)
  trap 'rm -rf "$programs"' EXIT
fi
if [ $# = 0 ]; then
  for file in recomp/tests/unit/*.cpp; do set -- "$@" "$(basename "$file" .cpp)"; done
fi

failed=()
for name in "$@"; do
  file=recomp/tests/unit/$name.cpp
  echo "== $name"
  read -ra with <<< "$(sed -n 's#^// With: ##p' "$file" | tr '\r\n' '  ')"
  "${CXX:-c++}" -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -pthread \
    -I recomp/runtime/include -I libs/scripting/include "$file" ${with[@]+"${with[@]}"} -o "$programs/$name" && "$programs/$name" || failed+=("$name")
done
if [ ${#failed[@]} != 0 ]; then
  echo "Failed: ${failed[*]}"
  exit 1
fi
