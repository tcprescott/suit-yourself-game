// The kinds of shop, and choosing one for each shop on a board.
//
// Ported from Fortune Avenue (GPL-3.0), see README.md for the credits.
#pragma once

#include <cstdint>
#include <vector>

#include "boardfile/board.h"

namespace boardfile {

struct ShopModel {
    int id;
    const char* name;            // in English
    int value() const { return id * 10; } // what the game's own shops of this kind cost
};

// Every kind the game has a building for, cheapest first.
const std::vector<ShopModel>& shopModels();
const ShopModel* findShopModel(int id); // nullptr if there is none

enum class ShopPick {
    ClosestValue, // the kind that normally costs the most like this shop
    Random,
};

struct ShopOptions {
    ShopPick pick = ShopPick::ClosestValue;
    bool unique = true;     // no kind twice, as far as there are enough
    bool onlyUnset = false; // leave shops alone that have a kind already
    std::uint32_t seed = 0; // for ShopPick::Random
};

// Chooses a kind for each shop, and returns the squares that changed. Values
// and prices stay as they are.
std::vector<int> assignShopModels(Board& board, const ShopOptions& options = {});

} // namespace boardfile
