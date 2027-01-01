#!/bin/bash
# build.sh TARGET VERSION WORKDIR [more arguments for package.py]
# Makes one installer from nothing: TARGET is windows-x64 (on Linux), linux-x64 or macos-arm64. It ends up in WORKDIR/out.
# No game files are needed. See recomp/docs/installer.md for what has to be installed first.
set -euo pipefail
target=$1; version=$2; mkdir -p "$3"; work=$(cd "$3" && pwd); shift 3
here=$(cd "$(dirname "$0")" && pwd)
base=$(sed -n 's/^base=//p' "$here/../recomp/setup.sh")
tree="$work/wiicompiled"

# The working copy is patched, so it's made anew each time. The download is kept.
if [ ! -d "$work/wiicompiled.git" ]; then
    git clone -q --bare https://github.com/patchzyy/Wiicompiled "$work/wiicompiled.new"
    mv "$work/wiicompiled.new" "$work/wiicompiled.git"
fi
rm -rf "$tree" "$work/kit"
git clone -q -c core.autocrlf=false -c core.eol=lf "$work/wiicompiled.git" "$tree"
git -C "$tree" checkout -q "$base"
git -C "$tree" submodule --quiet update --init
SOURCE_ONLY=1 FETCH_MBEDTLS=$([ "$target" = windows-x64 ] && echo 1 || true) \
    FS_BUILD_NAME="v$version" "$here/../recomp/setup.sh" "$tree"
case $target in
    windows-x64) name="SuitYourself-$version-Setup.exe" ;;
    macos-arm64) name="SuitYourself-$version.dmg" ;;
    linux-x64) name="SuitYourself-$version-x86_64.AppImage" ;;
esac
python3 "$here/build_kit.py" "$target" "$work/kit" --tree "$tree" --work "$work" --version "$version"
python3 "$here/package.py" "$work/kit" "$work/out/$name" --work "$work" "$@"
(cd "$work/out" && if command -v sha256sum > /dev/null; then sha256sum "$name"; else shasum -a 256 "$name"; fi)
# The server for online matches as a program of its own, last, so that a fault in it leaves the installer.
python3 "$here/server.py" "$target" "$work/out" "$version" --work "$work"
