// The picture on top of an event square, which shows what the square's venture card is about. It is drawn here from a
// few lines of SVG written for this project: nothing in it comes from the disc, a texture pack or another mod.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "boardfile/event_cards.h"
#include "fs_icon_art.h"

namespace FsEventArt {
// The shapes, in a square of 128 by 128.
std::string Svg(boardfile::EventCard card);
// The picture, solid to its edges, with sides of `size` pixels.
FsIconArt::Picture Draw(boardfile::EventCard card, int size);
// The picture as a whole TEX0 texture with its smaller versions, as the game's 3D library (nw4r) reads it.
std::vector<uint8_t> Texture(boardfile::EventCard card);
} // namespace FsEventArt
