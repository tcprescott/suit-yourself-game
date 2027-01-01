// Makes a picture from the game's Suit Yourself card, for the main menu and the sign while saving.
#pragma once

#include <cstdint>
#include <vector>

#include "fs_icon_art.h"

namespace FsCardPicture {
// The Suit Yourself card, cut out, from the player's game/game_board.cmpres. Empty if it is not there. It
// exists only in memory: it is made from the disc, so it must never be saved or shipped.
FsIconArt::Picture SuitYourself(const std::vector<uint8_t>& art);
// A square picture made smaller.
FsIconArt::Picture Shrink(const FsIconArt::Picture& from, int size);
} // namespace FsCardPicture
