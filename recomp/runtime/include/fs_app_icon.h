// Suit Yourself's own icon, drawn at any size. It knows nothing about the game or its disc.
#pragma once

#include "fs_icon_art.h"

namespace FsAppIcon {
// A square picture with sides of `size` pixels. Empty if it could not be drawn.
FsIconArt::Picture Draw(int size);
} // namespace FsAppIcon
