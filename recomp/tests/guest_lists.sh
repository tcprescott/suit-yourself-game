#!/bin/bash
# guest_lists.sh WII BUILD: builds guest_lists.cpp with Aurora's own test set-up and runs it, on Linux with clang.
#   WII    a WiiCompiled folder that setup.sh patched
#   BUILD  a folder for the build; keep it between runs
# FUZZ_ROUNDS and FUZZ_SEED make it try more, or other, random lists.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); mkdir -p "$2"; build=$(realpath "$2")
cat > "$build/guest_lists.cmake" <<EOF
cmake_language(DEFER DIRECTORY "$wii/aurora-main" CALL include "$build/target.cmake")
EOF
cat > "$build/target.cmake" <<EOF
get_target_property(sources gx_fifo_tests SOURCES)
get_target_property(links gx_fifo_tests LINK_LIBRARIES)
list(FILTER sources INCLUDE REGEX "/lib/")
list(TRANSFORM sources REPLACE "^[.][.]/" "$wii/aurora-main/")
add_executable(guest_lists "$here/guest_lists.cpp" "$wii/aurora-main/tests/gx_test_stubs.cpp" \${sources})
target_include_directories(guest_lists PRIVATE "$wii/aurora-main/include" "$wii/aurora-main/lib" "$wii/aurora-main/lib/dolphin/gx"
    "$wii/aurora-main/tests" "$wii/runtime/include" "$wii/runtime/src" "$wii/runtime/tests" "$wii/runtime/third_party/toml11")
target_compile_definitions(guest_lists PRIVATE AURORA TARGET_PC=1 MKW_GX_WORKER_TESTING=1)
target_link_libraries(guest_lists PRIVATE \${links})
EOF
cmake -S "$wii/aurora-main" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_PROJECT_aurora_INCLUDE="$build/guest_lists.cmake" -DAURORA_ENABLE_EXAMPLES=OFF -DAURORA_ENABLE_DVD=OFF \
    -DAURORA_ENABLE_CARD=OFF -DAURORA_ENABLE_THP=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_UNIX_CONSOLE_BUILD=ON "${@:3}" > "$build/cmake.log"
ninja -C "$build" guest_lists > "$build/build.log" || { grep error "$build/build.log"; exit 1; }
"$build/guest_lists" 2> "$build/messages.log"
