// The board beside the cubes in Round the Blocks, which lists the prizes: with other amounts, and the chance of each.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace FsSlotBoard {

constexpr uint32_t kWidth = 320, kHeight = 256;

// From the top: lucky sevens, warp, stocks, cards, cash. Without an amount a row keeps what the game shows there.
struct Row {
    std::string amount;
    int percent = 0;
};
using Rows = std::array<Row, 5>;

// Whether the game's picture, in its CMPR format, is this board. One of them has no stocks, for Easy Rules.
enum class Kind { None, Standard, Easy };
Kind KindOf(uint64_t hash);
// The game's picture with these rows, `scale` times as large, as RGBA.
std::vector<uint8_t> Draw(const uint8_t* game, Kind kind, const Rows& rows, int scale);

// From the next picture on, the game shows this board instead of its own, or its own again.
void Show(const Rows& rows);
void ShowGames();
// The game is about to draw with a texture.
void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format);

} // namespace FsSlotBoard
