#include "fs_event_art.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>    // NanoSVG's headers need it

#include "../third_party/nanosvg/nanosvg.h"
#include "../third_party/nanosvg/nanosvgrast.h"

namespace FsEventArt {
namespace {
using boardfile::EventKind;

// The dark line around every shape.
#define INK R"( stroke="#1d1a2e" stroke-width="5" stroke-linejoin="round" stroke-linecap="round"/>)"

constexpr const char* kMark =
    R"(<path d="M-9 -34Q-9 -41 0 -41Q9 -41 9 -34L6 8Q5 14 0 14Q-5 14 -6 8Z"/><circle cx="0" cy="30" r="9.5"/>)";

// The four suits, each in a box of 48 by 48.
constexpr const char* kSuits =
    R"svg(<g transform="translate(22 36) scale(.72)"><path d="M24 3C30 12 44 18.5 44 28C44 33.5 40 37 35.3 37C32 37 29 35.5 27.2 32.8C27.5 38 29 41.5 32.5 45H15.5C19 41.5 20.5 38 20.8 32.8C19 35.5 16 37 12.7 37C8 37 4 33.5 4 28C4 18.5 18 12 24 3Z" fill="#3b7bff")svg" INK
    R"svg(</g><g transform="translate(57 40) scale(.68)"><path d="M24 43C10 32 4 25.5 4 17C4 10 8.8 5 15 5C19 5 22.3 7.2 24 10.8C25.7 7.2 29 5 33 5C39.2 5 44 10 44 17C44 25.5 38 32 24 43Z" fill="#ff4a86")svg" INK
    R"svg(</g><g transform="translate(22 73) scale(.72)"><path d="M24 2.5C29.5 10 36.5 17.5 45 24C36.5 30.5 29.5 38 24 45.5C18.5 38 11.5 30.5 3 24C11.5 17.5 18.5 10 24 2.5Z" fill="#ffc81e")svg" INK
    R"svg(</g><g transform="translate(57 73) scale(.72)"><path d="M24 3A10 10 0 0 1 32.2 18.7A10 10 0 1 1 27 32.2C27.3 38 29 41.5 32.5 45H15.5C19 41.5 20.7 38 21 32.2A10 10 0 1 1 15.8 18.7A10 10 0 0 1 24 3Z" fill="#1fae50")svg" INK
    "</g>";

std::string Coin(const std::string& x, const std::string& y) {
    const std::string middle = "<circle cx=\"" + x + "\" cy=\"" + y + "\" r=\"";
    return middle + R"(23" fill="#ffcf2e")" INK + middle + R"(12.5" fill="none" stroke="#c98a00" stroke-width="4"/>)";
}

std::string Symbol(EventKind kind) {
    switch (kind) {
    case EventKind::Gold: return Coin("43", "63") + Coin("73", "83");
    case EventKind::Warp:    // a pin on a map
        return R"(<path d="M61 109C41 85 31 74 31 58A30 30 0 0 1 91 58C91 74 81 85 61 109Z" fill="#ff5a4d")" INK
               R"(<circle cx="61" cy="58" r="12" fill="#fff")" INK;
    case EventKind::Move:    // a die
        return R"(<path d="M61 31L97 49V89L61 109L25 89V49Z" fill="#fff")" INK
               R"(<path d="M25 49L61 68L97 49M61 68V109" fill="none")" INK
               R"(<ellipse cx="61" cy="49" rx="9" ry="5.5" fill="#e0243a"/><g fill="#1d1a2e"><circle cx="38" cy="71" r="4.6"/>)"
               R"(<circle cx="48" cy="89" r="4.6"/><circle cx="73" cy="88" r="4.6"/><circle cx="85" cy="69" r="4.6"/></g>)";
    case EventKind::Shops:
        return R"(<path d="M33 64H89V103H33Z" fill="#fff3d6")" INK R"(<path d="M61 35L97 65H25Z" fill="#ef4f45")" INK
               R"(<path d="M52 77H70V103H52Z" fill="#8a4b22")" INK;
    case EventKind::Stocks:    // a rising price
        return R"(<path d="M21 101L45 75L61 89L81 67" fill="none" stroke="#1d1a2e" stroke-width="20" stroke-linejoin="round" stroke-linecap="round"/>)"
               R"(<path d="M63 53H96V86Z" fill="#fff")" INK
               R"(<path d="M21 101L45 75L61 89L81 67" fill="none" stroke="#fff" stroke-width="11" stroke-linejoin="round" stroke-linecap="round"/>)";
    case EventKind::Suits: return kSuits;
    case EventKind::Arcade:    // a joystick
        return R"(<path d="M55 57H67V87H55Z" fill="#d9dbe6")" INK
               R"(<path d="M25 105V93Q25 85 33 85H89Q97 85 97 93V105Z" fill="#3f66e0")" INK
               R"(<circle cx="61" cy="47" r="17" fill="#ff3b47")" INK;
    case EventKind::Other: break;
    }
    // A card, for what has no symbol.
    return R"svg(<g transform="rotate(-7 64 64)"><rect x="31" y="17" width="66" height="94" rx="10" fill="#fff8e6")svg" INK
           R"svg(<rect x="39" y="25" width="50" height="78" rx="6" fill="#eedfff"/><g transform="translate(64 64) scale(.82)" fill="#8a35e0">)svg" +
           std::string(kMark) + "</g></g>";
}

#undef INK

struct Color { int r, g, b; };
Color From565(uint32_t value) {
    const int r = value >> 11 & 31, g = value >> 5 & 63, b = value & 31;
    return {r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2};
}
uint32_t To565(const Color& c) { return static_cast<uint32_t>(c.r >> 3 << 11 | c.g >> 2 << 5 | c.b >> 3); }
int Distance(const Color& a, const Color& b) {
    return (a.r - b.r) * (a.r - b.r) + (a.g - b.g) * (a.g - b.g) + (a.b - b.b) * (a.b - b.b);
}

// One 4x4 block of a compressed (CMPR) texture: two colors and, for each pixel, which mix of them it is.
void Compress(const std::array<Color, 16>& block, std::vector<uint8_t>& out) {
    size_t first = 0, second = 0;
    for (size_t i = 0; i < 16; ++i)
        for (size_t j = i + 1; j < 16; ++j)
            if (Distance(block[i], block[j]) > Distance(block[first], block[second])) first = i, second = j;
    uint32_t high = To565(block[first]), low = To565(block[second]);
    if (high < low) std::swap(high, low);
    if (high == low) high == 0 ? ++high : --low;    // the first must be the larger, or a mix would mean "clear"
    const Color a = From565(high), b = From565(low);
    const std::array<Color, 4> mixes = {a, b, Color{(2 * a.r + b.r) / 3, (2 * a.g + b.g) / 3, (2 * a.b + b.b) / 3},
                                        Color{(a.r + 2 * b.r) / 3, (a.g + 2 * b.g) / 3, (a.b + 2 * b.b) / 3}};
    uint32_t picks = 0;
    for (const Color& pixel : block) {
        uint32_t best = 0;
        for (uint32_t i = 1; i < 4; ++i)
            if (Distance(pixel, mixes[i]) < Distance(pixel, mixes[best])) best = i;
        picks = picks << 2 | best;
    }
    for (const uint32_t value : {high, low}) out.push_back(value >> 8 & 255), out.push_back(value & 255);
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(picks >> shift & 255);
}
constexpr int kLight = 55;    // percent

// A picture as a compressed texture: blocks of 8x8 pixels, each made of four of 4x4.
void Compress(const FsIconArt::Picture& picture, std::vector<uint8_t>& out) {
    const int side = picture.width;
    for (int y = 0; y < side; y += 8)
        for (int x = 0; x < side; x += 8)
            for (int part = 0; part < 4; ++part) {
                std::array<Color, 16> block;
                for (int i = 0; i < 16; ++i) {
                    const int at = ((y + part / 2 * 4 + i / 4) * side + x + part % 2 * 4 + i % 4) * 4;
                    const uint8_t* pixel = &picture.rgba[static_cast<size_t>(at)];
                    // Darker, because the board's light makes everything brighter: this is what comes out as drawn.
                    block[static_cast<size_t>(i)] = {pixel[0] * kLight / 100, pixel[1] * kLight / 100, pixel[2] * kLight / 100};
                }
                Compress(block, out);
            }
}
} // namespace

std::string Svg(boardfile::EventCard card) {
    // Purple like the mark on the small map, and red if the card costs the player something.
    const std::string inside = card.costs ? "#e8848a" : "#b49be8", outside = card.costs ? "#a8242f" : "#6a3fb4";
    std::string out = "<defs><radialGradient id=\"g\"><stop offset=\"0\" stop-color=\"" + inside +
                      "\"/><stop offset=\"1\" stop-color=\"" + outside + "\"/></radialGradient></defs>"
                      R"svg(<rect x="0" y="0" width="128" height="128" fill="url(#g)"/>)svg"
                      R"(<rect x="9" y="9" width="110" height="110" rx="17" fill="none" stroke="#fff" stroke-opacity=".45" stroke-width="3"/>)" +
                      Symbol(card.kind);
    if (card.kind != EventKind::Other)
        out += R"svg(<circle cx="103" cy="25" r="17" fill="#8a35e0" stroke="#fff" stroke-width="4"/><g transform="translate(103 26.5) scale(.3)" fill="#fff">)svg" +
               std::string(kMark) + "</g>";
    return out;
}

FsIconArt::Picture Draw(boardfile::EventCard card, int size) {
    FsIconArt::Picture out(size, size);
    std::string text = R"(<svg xmlns="http://www.w3.org/2000/svg" width="128" height="128">)" + Svg(card) + "</svg>";
    NSVGimage* image = nsvgParse(text.data(), "px", 96.0f);
    NSVGrasterizer* raster = nsvgCreateRasterizer();
    if (image != nullptr && raster != nullptr)
        nsvgRasterize(raster, image, 0, 0, static_cast<float>(size) / 128.0f, out.rgba.data(), size, size, size * 4);
    nsvgDeleteRasterizer(raster);
    nsvgDelete(image);
    return out;
}

std::vector<uint8_t> Texture(boardfile::EventCard card) {
    constexpr int side = 256, levels = 4;    // down to 32
    std::vector<uint8_t> out(0x40, 0);
    for (int level = 0; level < levels; ++level) Compress(Draw(card, side >> level), out);
    const auto put32 = [&out](size_t at, uint32_t value) {
        for (size_t i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(value >> (24 - i * 8));
    };
    constexpr uint32_t cmpr = 14;
    put32(0x00, 0x54455830);    // "TEX0"
    put32(0x04, static_cast<uint32_t>(out.size()));
    put32(0x08, 1);             // version
    put32(0x10, 0x40);          // where the pixels are
    put32(0x1C, static_cast<uint32_t>(side << 16 | side));
    put32(0x20, cmpr);
    put32(0x24, levels);
    put32(0x2C, 0x40400000);    // the last level, 3.0f
    return out;
}
} // namespace FsEventArt
