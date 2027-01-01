#!/bin/bash
# build.sh REF [WORKDIR]: build one version of the recomp on Linux without a graphics card.
# REF is any commit, branch or tag of this repository, or several joined with + to try them merged,
# such as origin/main+origin/some-fix. Prints the folder of the finished build.
# WORKDIR (default ~/testloop) must hold disc/ (your own extracted disc). Everything made from the disc
# stays in WORKDIR: never commit or share it. The first build takes about 10 minutes on 4 cores; later ones
# only compile what changed.
set -euo pipefail
main() {  # read whole before it runs, so that editing this file cannot upset a running build
repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
work=$(realpath "${2:-$HOME/testloop}")
IFS=+ read -ra refs <<<"$1"
sha=$(git -C "$repo" rev-parse --short=10 "${refs[0]}^{commit}")
if [ ${#refs[@]} -gt 1 ]; then
    tree=$(mktemp -d)
    git -C "$repo" worktree add -q --detach "$tree" "$sha"
    trap 'git -C "$repo" worktree remove --force "$tree"' EXIT
    # Fixed dates, so the same versions merged again give the same commit and reuse its build.
    export GIT_AUTHOR_DATE="2026-01-01T00:00:00Z" GIT_COMMITTER_DATE="2026-01-01T00:00:00Z"
    for ref in "${refs[@]:1}"; do git -C "$tree" merge -q --no-edit -m "Test build: merge $ref" "$ref" >&2; done
    sha=$(git -C "$tree" rev-parse --short=10 HEAD)
fi
out="$work/builds/$sha"
[ -x "$out/build/WiiCompiled" ] && { echo "$out"; exit 0; }
base=09784341
mkdir -p "$out"
export MSBUILDDISABLENODEREUSE=1   # a compiler left running would keep holding the lock below
exec 9>"$work/build.lock"; flock 9   # one build at a time
[ -x "$out/build/WiiCompiled" ] && { echo "$out"; exit 0; }
exec 3>&1 >"$out/build.log" 2>&1
trap 'echo "build of $sha failed; last lines of $out/build.log:" >&3; tail -n 15 "$out/build.log" >&3' ERR
step() { echo "== $1"; echo "$1" >"$out/step"; }

step "get sources"
if [ ! -d "$work/wiicompiled" ]; then
    git clone -c core.autocrlf=false -c core.eol=lf https://github.com/patchzyy/Wiicompiled "$work/wiicompiled.tmp"
    git -C "$work/wiicompiled.tmp" checkout -q $base
    git -C "$work/wiicompiled.tmp" submodule update --init
    mv "$work/wiicompiled.tmp" "$work/wiicompiled"
fi
new="$work/tree/new"
rm -rf "$new" "$out/src"
mkdir -p "$out/src" "$work/tree/wii"
git -C "$repo" archive "$sha" | tar x -C "$out/src"
cp -r "$work/wiicompiled" "$new"

step "patch and translate"
# dotnet leaves helper processes behind. They must not keep our output or the lock open.
export MSBUILDDISABLENODEREUSE=1 UseSharedCompilation=false
FS_BUILD_COMMIT=${sha:0:7} FS_BUILD_NUMBER=$(git -C "$repo" log -1 --format=%ct "$sha") CLOUD_BUILD=1 bash "$out/src/recomp/setup.sh" "$new" "$work/disc/sys/main.dol" "$work/disc/files/main.sel" 3>&- 9>&-
# Every version is compiled in the same folder, and only files that really changed are touched there,
# so only those are compiled again.
rsync -rlp --checksum --delete "$new/" "$work/tree/wii/"

step "configure"
cmake -S "$work/tree/wii/runtime" -B "$work/tree/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld -DMKW_BUILD_PRODUCTS=ON

step "compile"
ninja -C "$work/tree/build" WiiCompiled
mkdir -p "$out/build.part"
(cd "$work/tree/build" && cp -r WiiCompiled cacert.pem dsp_coef.bin initial_pipeline_cache.db wii_bootstrap "$out/build.part/")
mv "$out/build.part" "$out/build"
step "done"
echo "$out" >&3
}
main "$@"; exit
