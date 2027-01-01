#!/bin/bash
# apply_patches.sh WIICOMPILED_DIR
# Apply our patches to a WiiCompiled checkout. setup.sh runs it; on its own it needs no copy of the game.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
wii=$(realpath "$1")

# This list is closed, so that changes made side by side don't collide at its end. Name a new patch
# patches/50-NAME.patch, or patches/50-aurora-NAME.patch for aurora-main, and the loop below finds it.
git -C "$wii" apply "$here/patches/fortune-street.patch"
git -C "$wii" apply --unidiff-zero "$here/patches/wait-for-shaders.patch"
git -C "$wii" apply "$here/patches/keep-aspect.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-shader-waits.patch"
git -C "$wii" apply "$here/patches/prepare-shaders.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-whole-pixel-viewport.patch"
git -C "$wii" apply "$here/patches/test-mode.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-test-mode.patch"
git -C "$wii" apply "$here/patches/keyboard-mouse.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-mouse-position.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-picture-area.patch"
git -C "$wii" apply "$here/patches/button-icons.patch"
git -C "$wii" apply "$here/patches/script-mods.patch"
git -C "$wii" apply "$here/patches/mario-kart-volume.patch"
git -C "$wii" apply --unidiff-zero "$here/patches/board-editor.patch"
git -C "$wii" apply "$here/patches/mod-files.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-imgui-scale.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-test-input.patch"
git -C "$wii" apply "$here/patches/no-remote-setup.patch"
git -C "$wii" apply "$here/patches/miis.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-imgui-textures.patch"
git -C "$wii" apply "$here/patches/title-label.patch"
git -C "$wii" apply "$here/patches/menu-bar.patch"
git -C "$wii" apply "$here/patches/window-name.patch"
git -C "$wii" apply "$here/patches/custom-boards.patch"
git -C "$wii" apply "$here/patches/board-media.patch"
git -C "$wii" apply "$here/patches/community-downloads.patch"
git -C "$wii" apply "$here/patches/online.patch"
git -C "$wii" apply "$here/patches/mac-app.patch"
git -C "$wii" apply "$here/patches/own-windows.patch"
git -C "$wii" apply "$here/patches/downloads-input.patch"
git -C "$wii" apply "$here/patches/windows-exceptions.patch"
git -C "$wii/aurora-main" apply "$here/patches/aurora-own-windows.patch"
git -C "$wii" apply "$here/patches/match-setup.patch"
for patch in "$here"/patches/[0-9]*.patch; do
    [ -e "$patch" ] || continue
    case "$(basename "$patch")" in
        [0-9][0-9]-aurora-*) folder="$wii/aurora-main" ;;
        [0-9][0-9]-*) folder="$wii" ;;
        *) echo "$patch: start the name with two digits and a dash"; exit 1 ;;
    esac
    git -C "$folder" apply "$patch" || { echo "$(basename "$patch") does not fit on the patches before it"; exit 1; }
done
if [ -n "${CLOUD_BUILD:-}" ]; then
    git -C "$wii" apply "$here/patches/cloud-build.patch"
    git -C "$wii/aurora-main" apply "$here/patches/aurora-cpu-adapter.patch"
fi
