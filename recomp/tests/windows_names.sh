#!/bin/bash
# windows_names.sh WII OUT: builds windows_names.cpp with the linker's options for the real program and runs it in Wine.
#   WII  a WiiCompiled folder that setup.sh patched
#   OUT  a folder for the program
# Needs clang, lld, wine64 and g++-mingw-w64-x86-64-posix. LLD names another lld.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2")
words=$(grep -o 'LINKER:--pdb=[^"]*' "$wii/runtime/cmake/PublicProducts.cmake")
clang++ --target=x86_64-w64-mingw32 -std=c++20 -O1 -DTARGET_PC -I "$here/../runtime/include" -I "$wii/runtime/include" -I "$here/../../libs/netplay/include" \
    "$here/windows_names.cpp" "$here/../runtime/src/fs_host_trace.cpp" -fuse-ld=lld --ld-path="${LLD:-$(command -v ld.lld)}" "-Wl,${words#LINKER:}" \
    -static -pthread -ldbghelp -o "$out/windows_names.exe"
# Wine 9 falls over when the environment is large.
cd "$out" && env -i HOME="$out" PATH="$PATH" WINEPREFIX="$out/wine" WINEDEBUG=-all "$(command -v wine64 || echo /usr/lib/wine/wine64)" windows_names.exe
