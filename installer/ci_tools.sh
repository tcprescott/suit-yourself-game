#!/bin/bash
# ci_tools.sh TARGET: installs what build.sh needs on Ubuntu, beyond Git, CMake, Python and .NET. See recomp/docs/building.md.
set -euo pipefail
target=$1
export DEBIAN_FRONTEND=noninteractive
sudo apt-get update -q
if [ "$target" = windows-x64 ]; then
    # scons, g++ and zlib are for NSIS, which makes the installer (see package.py). Wine only runs one small tool of Microsoft's,
    # which writes headers. That tool is 32-bit.
    sudo dpkg --add-architecture i386
    sudo apt-get update -q
    sudo apt-get install -qy --no-install-recommends ninja-build scons g++ zlib1g-dev wine wine32:i386 wine64
else
    # Ubuntu 22.04 needs a newer C++ library than its own. It's linked into the game, so players don't need it.
    ! grep -q 'VERSION_ID="22.04"' /etc/os-release || sudo add-apt-repository -y ppa:ubuntu-toolchain-r/test
    sudo apt-get install -qy --no-install-recommends ninja-build squashfs-tools g++ g++-13 \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libibus-1.0-dev libdecor-0-dev \
        libx11-dev libx11-xcb-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libdrm-dev libgbm-dev libgl1-mesa-dev libegl1-mesa-dev \
        libvulkan-dev libcurl4-openssl-dev libssl-dev libgtk-3-dev
fi
