#include "fs_map_art.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "../third_party/nanosvg/nanosvg.h"
#include "../third_party/nanosvg/nanosvgrast.h"

namespace FsMapArt {
namespace {
constexpr uint32_t kBlack = 0x000000, kWhite = 0xFFFFFF;

std::string Hex(uint32_t color) {
    char text[8];
    std::snprintf(text, sizeof text, "#%06x", static_cast<unsigned>(color));
    return text;
}

// `color` with `share` of `other` in it.
std::string Mix(uint32_t color, uint32_t other, float share) {
    uint32_t mixed = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        const float a = static_cast<float>(color >> shift & 255), b = static_cast<float>(other >> shift & 255);
        mixed |= static_cast<uint32_t>(a + (b - a) * share + 0.5f) << shift;
    }
    return Hex(mixed);
}

// Puts the words that follow in place of each %1, %2 and so on.
template <class... Words>
std::string Fill(std::string_view shape, const Words&... words) {
    const std::string list[] = {words...};
    std::string out;
    for (size_t i = 0; i < shape.size(); ++i) {
        if (shape[i] == '%') out += list[shape[++i] - '1'];
        else out += shape[i];
    }
    return out;
}

std::string Path(std::string_view path, uint32_t color) {
    return "<path d=\"" + std::string(path) + "\" fill=\"" + Hex(color) + "\"/>";
}

std::string Tile(uint32_t color) { return Fill(R"(<rect x="3" y="3" width="42" height="42" rx="6" fill="%1"/>)", Hex(color)); }

constexpr const char* kHeart =
    "M24 43C10 32 4 25.5 4 17C4 10 8.8 5 15 5C19 5 22.3 7.2 24 10.8C25.7 7.2 29 5 33 5C39.2 5 44 10 44 17C44 2"
    "5.5 38 32 24 43Z";
constexpr const char* kSpade =
    "M24 3C30 12 44 18.5 44 28C44 33.5 40 37 35.3 37C32 37 29 35.5 27.2 32.8C27.5 38 29 41.5 32.5 45H15.5C19 4"
    "1.5 20.5 38 20.8 32.8C19 35.5 16 37 12.7 37C8 37 4 33.5 4 28C4 18.5 18 12 24 3Z";
constexpr const char* kDiamond =
    "M24 2.5C29.5 10 36.5 17.5 45 24C36.5 30.5 29.5 38 24 45.5C18.5 38 11.5 30.5 3 24C11.5 17.5 18.5 10 24 2.5"
    "Z";
constexpr const char* kClub =
    "M24 3A10 10 0 0 1 32.2 18.7A10 10 0 1 1 27 32.2C27.3 38 29 41.5 32.5 45H15.5C19 41.5 20.7 38 21 32.2A10 1"
    "0 0 1 1 15.8 18.7A10 10 0 0 1 24 3Z";

std::string Star(uint32_t color, uint32_t edge, uint32_t light) {
    return Fill(R"(<path d="%1" fill="%3" stroke="%3" stroke-width="7" stroke-linejoin="round"/>)"
                R"(<path d="%1" fill="%2" stroke="%2" stroke-width="3" stroke-linejoin="round"/>)"
                R"(<path d="M24 5.5L29.7 17.6L42.5 19.2L24 25Z" fill="%4"/>)",
                "M24 5.5L29.7 17.6L42.5 19.2L33 28.3L35.5 41.4L24 35L12.5 41.4L15 28.3L5.5 19.2L18.3 17.6Z",
                Hex(color), Hex(edge), Hex(light));
}

// A shop shows its owner's color.
std::string Shop(uint32_t color) {
    return Fill(R"(<rect x="3" y="3" width="42" height="42" rx="4" fill="%2"/>)"
                R"(<path d="M7 3H41Q45 3 45 7L39 11H11V39L5 44Q3 43 3 41V7Q3 3 7 3Z" fill="%3"/>)"
                R"(<rect x="10" y="10" width="28" height="28" rx="2" fill="%1"/>)",
                Hex(color), Mix(color, kBlack, 0.38f), Mix(color, kWhite, 0.42f));
}

std::string Pipe(uint32_t color) {
    return Fill(R"(<rect x="10" y="20" width="28" height="25" fill="%1"/><rect x="14" y="20" width="6" height="25" fill="%3"/>)"
                R"(<rect x="31" y="20" width="7" height="25" fill="%2"/><rect x="4" y="4" width="40" height="15" rx="3" fill="%1"/>)"
                R"(<rect x="9" y="4" width="7" height="15" fill="%3"/><path d="M35 4H41Q44 4 44 7V16Q44 19 41 19H35Z" fill="%2"/>)",
                Hex(color), Mix(color, kBlack, 0.45f), Mix(color, kWhite, 0.55f));
}

std::string Warp(uint32_t color) {
    return Fill(R"(<circle cx="24" cy="24" r="18" fill="none" stroke="#f2f2f5" stroke-width="5.5"/><circle cx="24" cy="24" r="11.5" fill="%1"/>)"
                R"(<path d="M16.5 23A7.5 7.5 0 0 1 24 15.5" fill="none" stroke="%2" stroke-width="3.5" stroke-linecap="round"/>)",
                Hex(color), Mix(color, kWhite, 0.7f));
}

std::string Door(uint32_t color) {
    return Fill(R"(<path d="M5 45V22A19 19 0 0 1 43 22V45Z" fill="%1"/><path d="M13 45V23A11 11 0 0 1 35 23V45Z" fill="%2"/>)"
                R"(<circle cx="29.5" cy="31" r="3" fill="%3"/>)",
                Hex(color), Mix(color, kBlack, 0.72f), Mix(color, kWhite, 0.6f));
}

std::string Gate(uint32_t color) {
    return Tile(color) +
           Fill(R"(<path d="M3 31L22 12H34L3 43ZM14 45L45 14V26L26 45ZM3 19L10 12H3ZM38 45L45 38V45Z" fill="%1"/>)"
                R"(<rect x="3" y="3" width="42" height="9" rx="4" fill="%2"/>)",
                Mix(color, kBlack, 0.75f), Mix(color, kWhite, 0.35f));
}

std::string Lift(uint32_t color) {
    return Fill(R"(<path d="M10 24L24 10L38 24M10 39L24 25L38 39" fill="none" stroke="%1" stroke-width="7" stroke-linecap="round" stroke-linejoin="round"/>)",
                Hex(color));
}

std::string Flame(uint32_t outside, uint32_t inside, uint32_t behind) {
    return Tile(behind) +
           Path("M25 5C27 13 37 18 37 29C37 37 31.5 42 24 42C16.5 42 11 37 11 29.5C11 23.5 14.5 20.5 16 15.5C18.5 17 19.5 19 19.8 21.5"
                "C23.5 17.5 25.5 12 25 5Z", outside) +
           Path("M24.5 24C26 28 30 29.5 30 34C30 38 27.5 40 24 40C20.5 40 18 38 18 34.3C18 30 22.5 28.5 24.5 24Z", inside);
}

constexpr const char* kBank =
    R"(<g fill="#ffd469"><path d="M24 4L44 15.5V19H4V15.5Z"/><rect x="8.5" y="21" width="6" height="14"/><rect x="21" y="21" width="6" height="14"/>)"
    R"(<rect x="33.5" y="21" width="6" height="14"/><rect x="4" y="37" width="40" height="7" rx="1.5"/></g>)";
// A joystick.
constexpr const char* kArcade =
    R"svg(<g fill="#1c1208" transform="translate(3.4 3.4) scale(.86)"><circle cx="24" cy="13.5" r="8"/><rect x="21.3" y="19" width="5.4" height="14"/>)svg"
    R"(<path d="M12 31H36Q41 31 41 36V41H7V36Q7 31 12 31Z"/></g>)";
constexpr const char* kVenture =
    R"(<path d="M14.5 17.5C14.5 11.5 18.5 8 24.3 8C30.3 8 34.3 11.3 34.3 16.3C34.3 22.6 24.6 23 24.6 30.5" fill="none" stroke="#2fd968" )"
    R"(stroke-width="7.5" stroke-linecap="round" stroke-linejoin="round"/><circle cx="24.5" cy="40" r="4.3" fill="#2fd968"/>)";
constexpr const char* kEventMark =
    R"(<path d="M20 9.5Q20 6 24 6Q28 6 28 9.5L26.9 28Q26.7 30.5 24 30.5Q21.3 30.5 21.1 28Z" fill="#c77dff" stroke="#c77dff" )"
    R"(stroke-width="2" stroke-linejoin="round"/><circle cx="24" cy="39" r="4.7" fill="#c77dff"/>)";
constexpr const char* kDots =
    R"(<circle cx="13" cy="13" r="5" fill="#1d2140"/><circle cx="24" cy="24" r="5" fill="#1d2140"/><circle cx="35" cy="35" r="5" fill="#1d2140"/>)";
constexpr const char* kPrices =
    R"(<path d="M9 35L19 24L26 30L37 16" fill="none" stroke="#fff" stroke-width="5.5" stroke-linecap="round" stroke-linejoin="round"/>)"
    R"(<path d="M27.5 10.5H41.5V24.5Z" fill="#fff" stroke="#fff" stroke-width="2" stroke-linejoin="round"/>)";
constexpr const char* kButton =
    R"(<circle cx="24" cy="26.5" r="15" fill="#7a1405"/><circle cx="24" cy="23" r="15" fill="#ffd21f"/>)"
    R"(<path d="M14 21A10.5 10.5 0 0 1 24 13" fill="none" stroke="#fff6b8" stroke-width="4" stroke-linecap="round"/>)";
constexpr const char* kCannon =
    R"svg(<g transform="rotate(-35 18 28)"><path d="M10 17.5Q3 17.5 3 28Q3 38.5 10 38.5H42V17.5Z" fill="#a9adba"/>)svg"
    R"(<path d="M10 17.5Q3 17.5 3 28H42V17.5Z" fill="#cfd2dc"/><rect x="38" y="14.5" width="8" height="27" rx="3" fill="#eef0f6"/></g>)"
    R"(<circle cx="17" cy="35" r="9.5" fill="#d99a4a"/><circle cx="17" cy="35" r="4" fill="#5a3410"/>)";

// Pixels of ours for one of the result, each way, so that icons can be narrower than high.
constexpr int kFiner = 4;

// Draws an icon on black into a part of the picture.
void DrawIcon(NSVGrasterizer* raster, int icon, std::vector<uint8_t>& picture, int stride, int left, int top, int width, int height) {
    const std::string shapes = Svg(icon);
    if (shapes.empty()) return;
    std::string text = R"(<svg xmlns="http://www.w3.org/2000/svg" width="48" height="48">)" + shapes + "</svg>";
    NSVGimage* image = nsvgParse(text.data(), "px", 96.0f);
    if (image == nullptr) return;
    const int side = std::max(width, height) * kFiner;
    std::vector<uint8_t> fine(static_cast<size_t>(side) * side * 4);
    nsvgRasterize(raster, image, 0, 0, static_cast<float>(side) / 48.0f, fine.data(), side, side, side * 4);
    nsvgDelete(image);
    for (int y = 0; y < height; ++y) {
        const int y0 = y * side / height, y1 = (y + 1) * side / height;
        for (int x = 0; x < width; ++x) {
            const int x0 = x * side / width, x1 = (x + 1) * side / width;
            uint32_t sum[3] = {};
            for (int fy = y0; fy < y1; ++fy)
                for (int fx = x0; fx < x1; ++fx) {
                    const uint8_t* pixel = &fine[(static_cast<size_t>(fy) * side + fx) * 4];
                    for (int c = 0; c < 3; ++c) sum[c] += static_cast<uint32_t>(pixel[c]) * pixel[3];
                }
            const uint32_t all = static_cast<uint32_t>((y1 - y0) * (x1 - x0)) * 255;
            uint8_t* out = &picture[(static_cast<size_t>(top + y) * stride + left + x) * 4];
            for (int c = 0; c < 3; ++c) out[c] = static_cast<uint8_t>((sum[c] + all / 2) / all);
        }
    }
}
} // namespace

std::string Svg(int icon) {
    // In the order of the game's picture: nobody's, and the sixteen colors a player can have.
    constexpr uint32_t shops[] = {0x6A6A70, 0xD81824, 0x1B6CF0, 0xECD200, 0x0EA23C, 0xDDD2B4, 0x234A9C, 0x6ADC14, 0xF08AB8,
                                  0xF0A400, 0xF06408, 0x22604F, 0x82400F, 0xC010C0, 0x8428A4, 0x56AEEA, 0x9A143C};
    if (icon >= 10 && icon < 27) return Shop(shops[icon - 10]);
    switch (icon) {
    case 0: case kBig: return Path(kHeart, kWhite);
    case 1: case kBig + 1: return Path(kSpade, kWhite);
    case 2: case kBig + 2: return Path(kDiamond, kWhite);
    case 3: case kBig + 3: return Path(kClub, kWhite);
    case 4: return Star(0xFFD51F, 0x8A5A00, 0xFFEF8C);
    case kBoom: return Star(0xFF5A4D, 0x7A0F16, 0xFF9D8A);
    case 5:
        return Tile(0x26348F) + Path("M29 7.5A17 17 0 1 0 41 30A14 14 0 0 1 29 7.5Z", 0xFFD93B) +
               R"(<circle cx="37" cy="14" r="2.7" fill="#fff"/>)";
    case 6: return Tile(kWhite) + kDots;
    case 8: return kVenture;
    case kEvent: return kEventMark;
    case 9: return R"(<circle cx="24" cy="24" r="17" fill="#5c5c62"/>)";
    case 27: return Warp(0xFFB400);
    case 28: return Warp(0xA052F0);
    case 32: return Warp(0x18B04A);
    case 33: return Warp(0xF0287A);
    case 37: return Warp(0x1F7AF5);
    case 29: return Pipe(0xEF4A1A);
    case 34: return Pipe(0x1FC43A);
    case 48: return Pipe(0xE6B400);
    case 49: return Pipe(0x1A86F0);
    case 30: case kBig + 4: return kBank;
    case kBig + 5: return Tile(0xFFC043) + kArcade;
    case 35: return Tile(0x0F7F63) + kPrices;
    case 36: return Tile(0xB3260F) + kButton;
    case 38: return kCannon;
    case 39: return Gate(0xFFC414);
    case 46: return Gate(0x17B9F2);
    case 47: return Gate(0x9A9CA6);
    case 40: return Door(0x35B8DC);
    case 50: return Door(0xF56AD2);
    case 51: return Door(0xF7B21A);
    case 52: return Door(0x52D22A);
    case 41: return Flame(0xFF7A2E, 0xFFE08A, 0x7D1616);
    case 42: return Flame(0x8D8F99, 0xD2D4DC, 0x33343C);
    case 43: return Lift(0xFF4B30);
    case 44: return Lift(0xA9ABB5);
    default: return {};
    }
}

std::vector<uint8_t> Draw(const Sheet& sheet, int scaleX, int scaleY) {
    const int stride = sheet.width * scaleX;
    std::vector<uint8_t> picture(static_cast<size_t>(stride) * sheet.height * scaleY * 4);
    for (size_t i = 3; i < picture.size(); i += 4) picture[i] = 255;
    NSVGrasterizer* raster = nsvgCreateRasterizer();
    if (raster == nullptr) return picture;
    const auto draw = [&](int icon, int x, int y, int width, int height) {
        if (x + width > sheet.width || y + height > sheet.height) return;
        DrawIcon(raster, icon, picture, stride, x * scaleX, y * scaleY, width * scaleX, height * scaleY);
    };
    for (int i = 0; i < kSmall; ++i)
        draw(i, i % kColumns * sheet.smallWidth, i / kColumns * sheet.smallHeight, sheet.smallWidth, sheet.smallHeight);
    for (int i = 0; i < kBigCount; ++i)
        draw(kBig + i, kColumns * sheet.smallWidth, i * sheet.bigHeight, sheet.bigWidth, sheet.bigHeight);
    nsvgDeleteRasterizer(raster);
    const int left = kNothing % kColumns * sheet.smallWidth * scaleX, top = kNothing / kColumns * sheet.smallHeight * scaleY;
    for (int y = top; y < top + sheet.smallHeight * scaleY; ++y)
        for (int x = left; x < left + sheet.smallWidth * scaleX; ++x) picture[(static_cast<size_t>(y) * stride + x) * 4 + 3] = 0;
    return picture;
}

} // namespace FsMapArt
