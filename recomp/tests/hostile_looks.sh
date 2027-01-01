#!/bin/bash
# hostile_looks.sh WII BUILD: builds hostile_looks.cpp with Aurora's real code and the address sanitizer and runs it, on
# Linux with clang.
#   WII    a WiiCompiled folder that apply_patches.sh patched
#   BUILD  a folder for the build; keep it between runs
# FUZZ_ROUNDS and FUZZ_SEED make it try more, or other, random registers.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); mkdir -p "$2"; build=$(realpath "$2")
cat > "$build/hostile_looks.cmake" <<EOF
cmake_language(DEFER DIRECTORY "$wii/aurora-main" CALL include "$build/target.cmake")
EOF
cat > "$build/target.cmake" <<EOF
get_target_property(links gfx_recording_tests LINK_LIBRARIES)
add_executable(hostile_looks "$here/hostile_looks.cpp")
target_include_directories(hostile_looks PRIVATE "$wii/aurora-main/include" "$wii/aurora-main/lib")
target_compile_definitions(hostile_looks PRIVATE AURORA TARGET_PC=1)
target_link_libraries(hostile_looks PRIVATE \${links})
EOF
cmake -S "$wii/aurora-main" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_C_FLAGS="-fsanitize=address -g1" -DCMAKE_CXX_FLAGS="-fsanitize=address -g1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address" \
    -DBUILD_TESTING=ON -DCMAKE_PROJECT_aurora_INCLUDE="$build/hostile_looks.cmake" -DAURORA_ENABLE_EXAMPLES=OFF -DAURORA_ENABLE_DVD=OFF \
    -DAURORA_ENABLE_CARD=OFF -DAURORA_ENABLE_THP=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_UNIX_CONSOLE_BUILD=ON "${@:3}" > "$build/cmake.log"
ninja -C "$build" hostile_looks > "$build/build.log" || { grep error "$build/build.log"; exit 1; }
"$build/hostile_looks" 2> "$build/messages.log" || { grep -m5 -A12 "ERROR\|terminate" "$build/messages.log"; exit 1; }
