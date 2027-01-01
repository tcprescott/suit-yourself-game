#!/bin/bash
# community_shot.sh WII BUILD SITE OUT STEP...: builds community_shot and runs its steps, on Linux.
#   WII    a WiiCompiled folder that setup.sh patched
#   BUILD  its CMake build folder, with libSDL3.a, community and mkw_platform built
#   SITE   what libs/community/tests/site_replica.py made; "" for the real servers
#   OUT    a folder for the program and the game's data; keep it between runs to keep the downloads
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1"); build=$(realpath "$2"); site=$3; mkdir -p "$4"; out=$(realpath "$4"); shift 4
if [ "$out/community_shot" -ot "$here/community_shot.cpp" ] || [ "$out/community_shot" -ot "$here/../runtime/src/fs_downloads.cpp" ] ||
   [ "$out/community_shot" -ot "$build/community/libcommunity.a" ]; then
    clang++ -std=c++20 -O1 -g -DTARGET_PC -I "$here/../runtime/include" -I "$wii/runtime/include" -I "$wii/runtime/community/include" \
        -I "$wii/runtime/boardfile/include" -I "$wii/runtime/boardeditor/include" -I "$wii/aurora-main/include" \
        -I "$wii/runtime/third_party/toml11" -I "$build/_deps/sdl-src/include" -I "$build/_deps/imgui-src" \
        "$here/community_shot.cpp" "$here/../runtime/src/fs_menu.cpp" -o "$out/community_shot" \
        "$build/community/libcommunity.a" "$build/boardeditor/libboardeditor.a" "$build/community/libcommunity_miniz.a" \
        "$build/boardfile/libboardsettings.a" "$build/boardfile/libboardfile.a" "$build/_deps/yaml-cpp-build/libyaml-cpp.a" \
        "$build/aurora-build/extern/libimgui.a" "$build/libmkw_platform.a" "$build/_deps/sdl-build/libSDL3.a" -lfreetype -lpthread -ldl -lm
fi
if [ -n "$site" ]; then
    # A curl that asks this computer instead of the real servers.
    mkdir -p "$out/bin"
    cat > "$out/bin/curl" <<'EOF'
#!/bin/bash
echo "$*" >> "$(dirname "$0")/../curl.log"
args=("$@"); last=$((${#args[@]} - 1))
args[$last]="http://127.0.0.1:8765/${args[$last]#https://}"
exec /usr/bin/curl "${args[@]}" --proto =http --proto-redir =http --noproxy 127.0.0.1
EOF
    chmod +x "$out/bin/curl"
    python3 -I -m http.server 8765 --bind 127.0.0.1 --directory "$site" >/dev/null 2>&1 &
    trap "kill $!" EXIT
    export PATH="$out/bin:$PATH"
    sleep 1
fi
export XDG_DATA_HOME="$out/data"
"$out/community_shot" "$@"
