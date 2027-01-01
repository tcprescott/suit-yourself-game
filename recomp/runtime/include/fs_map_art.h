// Draws the icons of the small board map. Each is a few lines of SVG, written for this project, so it is sharp at any
// size and nothing comes from the game. It knows nothing about the game's memory.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace FsMapArt {

// The game keeps all icons in one picture: small ones in rows of five, and from kBig on a column of larger ones.
inline constexpr int kColumns = 5, kSmall = 53, kBig = 0x80, kBigCount = 6;
// Places in that picture which the game never shows. We use them for squares that had no icon of their own.
inline constexpr uint8_t kBoom = 7, kEvent = 31;
inline constexpr uint8_t kNothing = 45;    // see-through

// Sizes in texels of the game's picture: the whole, a small icon and a large one.
struct Sheet {
    int width, height;
    int smallWidth, smallHeight, bigWidth, bigHeight;
};

// The SVG shapes of an icon, on 48 by 48 units. Empty if there is none.
std::string Svg(int icon);
// The whole picture with `scaleX` by `scaleY` pixels for each texel: 8 bits each of red, green, blue and alpha.
std::vector<uint8_t> Draw(const Sheet& sheet, int scaleX, int scaleY);

} // namespace FsMapArt
