#!/bin/bash
# setup.sh WIICOMPILED_DIR MAIN_DOL MAIN_SEL
# Patch a WiiCompiled checkout for Fortune Street (USA, ST7E01) and translate your own copy of the game.
# On Windows, run it from Git Bash; set PYTHON=python if python3 is not a real Python.
# Everything it makes from the disc stays inside WIICOMPILED_DIR. Never commit or share that folder.
# SOURCE_ONLY=1 setup.sh WIICOMPILED_DIR stops before the part that needs the game; the installer is built from that.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1")
if [ -z "${SOURCE_ONLY:-}" ]; then dol=$(realpath "$2"); sel=$(realpath "$3"); fi
base=09784341
python=${PYTHON:-python3}
[ "$(git -C "$wii" rev-parse --short=8 HEAD)" = "$base" ] || { echo "check out WiiCompiled commit $base first"; exit 1; }
if [ -n "$(git -C "$wii" ls-files --eol runtime translator | grep 'w/crlf')" ]; then
    echo "WiiCompiled was checked out with Windows line endings; clone it with -c core.autocrlf=false -c core.eol=lf"; exit 1
fi
[ -n "${SOURCE_ONLY:-}" ] || [ "$(sha1sum < "$dol" | cut -c1-40)" = 6c7ed3015c1aed62686d09cc068e57789cfbecd0 ] || { echo "main.dol is not the USA version (ST7E01 rev 0)"; exit 1; }

"$here/apply_patches.sh" "$wii"
cp -r "$here/runtime/." "$wii/runtime/"
# WiiCompiled's own build scripts don't let CMake download anything, so get what our libraries need here.
# fetch FOLDER URL CMAKELISTS: the commit that CMAKELISTS pins with GIT_TAG
fetch() {
    git init -q "$1"
    git -C "$1" fetch -q --depth 1 "$2" "$(sed -n 's/^ *GIT_TAG \([0-9a-f]\{40\}\)).*/\1/p' "$3")"
    git -C "$1" checkout -q FETCH_HEAD
    rm -rf "$1/.git"
}
# The script library, and Luau.
cp -r "$here/../libs/scripting" "$wii/runtime/scripting"
fetch "$wii/runtime/scripting/luau" https://github.com/luau-lang/luau.git "$wii/runtime/scripting/CMakeLists.txt"
# The board editor, the board files it reads and writes, and yaml-cpp.
cp -r "$here/../libs/boardfile" "$here/../libs/boardeditor" "$wii/runtime/"
fetch "$wii/runtime/boardfile/yaml-cpp" https://github.com/jbeder/yaml-cpp.git "$wii/runtime/boardfile/CMakeLists.txt"
# The mod editor, and its text box.
cp -r "$here/../libs/modeditor" "$wii/runtime/"
fetch "$wii/runtime/modeditor/texteditor" https://github.com/goossens/ImGuiColorTextEdit.git "$wii/runtime/modeditor/CMakeLists.txt"
# Community boards and texture packs, and miniz, which unpacks them.
cp -r "$here/../libs/community" "$wii/runtime/"
fetch "$wii/runtime/community/miniz" https://github.com/richgel999/miniz.git "$wii/runtime/community/CMakeLists.txt"
# Online play. Windows also needs mbedTLS, which WiiCompiled gets by itself elsewhere.
cp -r "$here/../libs/netplay" "$wii/runtime/"
mkdir -p "$wii/relay" && cp -r "$here/../relay/public" "$wii/relay/"    # the page for phones, for a server in the game
if [[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* || -n "${FETCH_MBEDTLS:-}" ]]; then
    pin="$wii/runtime/cmake/MbedTLSPin.cmake"
    version=$(sed -n 's/^set(MKW_MBEDTLS_VERSION "\(.*\)")/\1/p' "$pin")
    mbedtls="$wii/runtime/netplay/mbedtls"
    mkdir "$mbedtls"
    curl -fsSL -o "$mbedtls.tar.bz2" "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$version/mbedtls-$version.tar.bz2"
    [ "$(sha256sum < "$mbedtls.tar.bz2" | cut -c1-64)" = "$(sed -n 's/^set(MKW_MBEDTLS_SHA256 "\(.*\)")/\1/p' "$pin")" ] \
        || { echo "the download of mbedTLS is damaged"; exit 1; }
    # Its tests hold links, which Windows can't always make.
    (cd "$mbedtls" && tar xjf ../mbedtls.tar.bz2 --strip-components=1 --exclude='*/tests/*' --exclude='*/docs/*')
    rm "$mbedtls.tar.bz2"
fi
# Party mode: phones as controllers.
cp -r "$here/../libs/party" "$wii/runtime/"
# Miis, and the Mii maker.
cp -r "$here/../libs/mii" "$here/../libs/miimaker" "$wii/runtime/"
# The settings of a match in one file.
cp -r "$here/../libs/matchsetup" "$wii/runtime/"
# What the title screen says: the commit, and a + if files were changed since. A release is named after its version.
commit=${FS_BUILD_COMMIT:-$(git -C "$here" describe --always --abbrev=7 --exclude='*' --dirty=+ 2>/dev/null || true)}
name=${FS_BUILD_NAME:-$commit}
# And its number for online play: the time of the commit, so a newer version has a higher one.
number=${FS_BUILD_NUMBER:-$(git -C "$here" log -1 --format=%ct 2>/dev/null || echo 1)}
printf '#define FS_BUILD_NAME "%s"\n#define FS_BUILD_COMMIT "%s"\n#define FS_BUILD_NUMBER %sU\n' "$name" "$commit" "$number" > "$wii/runtime/include/fs_build_name.h"
project="$wii/projects/fortune-street"
mkdir -p "$project/private"
cp "$here/project/recomp.yml" "$project/"
"$python" "$here/tools/empty_pipeline_cache.py" "$wii/runtime/assets/pipeline/initial_pipeline_cache.db"
if [ -n "${SHADER_LIST:-}" ]; then cp "$SHADER_LIST" "$wii/runtime/assets/pipeline/initial_pipeline_cache.db"; fi
if [ -n "${SOURCE_ONLY:-}" ]; then exit; fi
"$python" "$here/tools/make_map.py" "$sel" "$project/MAP.txt"
"$python" "$here/tools/patch_dol.py" "$dol" "$wii" "$project/MAP.txt" "$project/private/main.dol"

cd "$wii"
export DOTNET_ROLL_FORWARD=${DOTNET_ROLL_FORWARD:-Major}  # a newer .NET will do when 8 is missing
dotnet build -c Release translator/src/Translator.Cli
translate() {
    dotnet translator/src/Translator.Cli/bin/Release/net8.0/Translator.Cli.dll translate-recursive 0x80004050 \
        --project projects/fortune-street/recomp.yml --outdir generated/functions \
        --output-metadata generated/base_translation_output.json --prune-stale \
        --native-source-dir runtime/src --emit-build-shards generated/build_shards
}
translate
# The first pass shows which code the symbol table misses; the second includes it.
"$python" "$here/tools/find_functions.py" "$project/private/main.dol" "$project/MAP.txt" generated/functions
"$python" "$here/tools/patch_dol.py" "$dol" "$wii" "$project/MAP.txt" "$project/private/main.dol"
translate
dotnet translator/src/Translator.Cli/bin/Release/net8.0/Translator.Cli.dll generate-data-init --project projects/fortune-street/recomp.yml
