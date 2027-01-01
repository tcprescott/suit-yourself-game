// Draws the board of fs_slot_board.h. Its own file, so that recomp/tests/slot_board.sh can draw it without the game.
#include "fs_slot_board.h"

#include <algorithm>
#include <cstdio>

#include "../third_party/nanosvg/nanosvg.h"
#include "../third_party/nanosvg/nanosvgrast.h"

namespace FsSlotBoard {
namespace {
using Pixel = std::array<uint8_t, 4>;

struct Canvas {
    int width, height;
    std::vector<Pixel> pixels;
    std::size_t place(int x, int y) const { return static_cast<std::size_t>(std::clamp(y, 0, height - 1)) * width + std::clamp(x, 0, width - 1); }
    Pixel& at(int x, int y) { return pixels[place(x, y)]; }
    const Pixel& at(int x, int y) const { return pixels[place(x, y)]; }
};

Pixel From565(uint32_t v) {
    return {static_cast<uint8_t>((v >> 11) * 255 / 31), static_cast<uint8_t>((v >> 5 & 63) * 255 / 63), static_cast<uint8_t>((v & 31) * 255 / 31), 255};
}

// CMPR: tiles of 8x8 pixels, each of four blocks with two colors and two in between.
Canvas Decode(const uint8_t* data) {
    Canvas out{static_cast<int>(kWidth), static_cast<int>(kHeight), std::vector<Pixel>(kWidth * kHeight)};
    for (int y = 0; y < out.height; y += 8)
        for (int x = 0; x < out.width; x += 8)
            for (int block = 0; block < 4; ++block, data += 8) {
                const uint32_t one = data[0] << 8 | data[1], two = data[2] << 8 | data[3];
                const Pixel a = From565(one), b = From565(two);
                const auto mix = [&](int of, int with) {
                    Pixel p{0, 0, 0, 255};
                    for (int i = 0; i < 3; ++i) p[i] = static_cast<uint8_t>((a[i] * of + b[i] * with) / (of + with));
                    return p;
                };
                std::array<Pixel, 4> colors{a, b, mix(1, 1), Pixel{0, 0, 0, 0}};
                if (one > two) colors = {a, b, mix(2, 1), mix(1, 2)};
                for (int i = 0; i < 16; ++i)
                    out.at(x + (block & 1) * 4 + i % 4, y + (block >> 1) * 4 + i / 4) = colors[data[4 + i / 4] >> (6 - i % 4 * 2) & 3];
            }
    return out;
}

// Where the rows are in the game's picture. Text begins right of the line in the middle, at kLeft.
struct Band { int top, bottom; };
constexpr int kLeft = 166, kRight = 300, kHalfText = 20;
constexpr std::array<Band, 5> kStandard{Band{1, 54}, Band{59, 102}, Band{107, 149}, Band{154, 197}, Band{202, 252}};
constexpr std::array<Band, 5> kEasy{Band{1, 63}, Band{69, 127}, Band{0, 0}, Band{133, 187}, Band{193, 252}};

// Characters of our own, as lines in a box of 10x14; the sign for percent is 14 wide.
struct Shape { char letter; float width; const char* path; };
constexpr std::array kShapes{
    Shape{'0', 10, "M5 1.5C7.6 1.5 8.5 4 8.5 7S7.6 12.5 5 12.5 1.5 10 1.5 7 2.4 1.5 5 1.5Z"},
    Shape{'1', 8, "M2 3.9L5 1.5V12.5"},
    Shape{'2', 10, "M1.8 4.4C2 2.5 3.4 1.5 5 1.5C7 1.5 8.3 2.7 8.3 4.4C8.3 7 2.2 9.3 1.7 12.5H8.5"},
    Shape{'3', 10, "M1.8 3C2.5 2 3.7 1.5 5 1.5C7 1.5 8.1 2.6 8.1 4C8.1 5.7 6.8 6.6 4.6 6.6C7 6.6 8.5 7.7 8.5 9.4C8.5 11.3 7 12.5 5 12.5C3.6 12.5 2.4 12 1.6 10.9"},
    Shape{'4', 10, "M6.6 12.5V1.5L1.4 9.3H8.8"},
    Shape{'5', 10, "M8 1.5H2.9L2.3 6.5C3.1 5.8 4 5.5 5 5.5C7.1 5.5 8.5 6.9 8.5 8.9C8.5 11.1 7 12.5 5 12.5C3.5 12.5 2.4 12 1.6 11"},
    Shape{'6', 10, "M7.8 2.8C7.1 1.9 6.2 1.5 5.2 1.5C2.8 1.5 1.5 4 1.5 7.6C1.5 10.9 2.9 12.5 5 12.5C7.1 12.5 8.5 11 8.5 9C8.5 7 7.1 5.7 5.1 5.7C3.5 5.7 2.1 6.6 1.6 8.2"},
    Shape{'7', 10, "M1.5 1.5H8.5L4 12.5"},
    Shape{'8', 10, "M5 6.6C3 6.6 2 5.6 2 4.1C2 2.5 3.2 1.5 5 1.5S8 2.5 8 4.1C8 5.6 7 6.6 5 6.6C2.7 6.6 1.5 7.8 1.5 9.5C1.5 11.4 2.9 12.5 5 12.5S8.5 11.4 8.5 9.5C8.5 7.8 7.3 6.6 5 6.6Z"},
    Shape{'9', 10, "M2.2 11.2C2.9 12.1 3.8 12.5 4.8 12.5C7.2 12.5 8.5 10 8.5 6.4C8.5 3.1 7.1 1.5 5 1.5C2.9 1.5 1.5 3 1.5 5C1.5 7 2.9 8.3 4.9 8.3C6.5 8.3 7.9 7.4 8.4 5.8"},
    Shape{'G', 10, "M8.2 5.2C7.6 4 6.6 3.4 5.4 3.4C3.3 3.4 2 5.1 2 8S3.3 12.5 5.4 12.5C7.2 12.5 8.3 11.4 8.3 9.4V8.6H5.8"},
    Shape{'%', 14, "M11.3 1.5L2.7 12.5M3.6 1.7C5 1.7 5.6 2.7 5.6 4S5 6.3 3.6 6.3 1.6 5.3 1.6 4 2.2 1.7 3.6 1.7ZM10.4 7.7C11.8 7.7 12.4 8.7 12.4 10S11.8 12.3 10.4 12.3 8.4 11.3 8.4 10 9 7.7 10.4 7.7Z"}};
constexpr float kGap = 2.2f;    // between two letters, for the thick lines

const Shape* Find(char letter) {
    const auto found = std::find_if(kShapes.begin(), kShapes.end(), [letter](const Shape& shape) { return shape.letter == letter; });
    return found == kShapes.end() ? nullptr : &*found;
}

float Width(const std::string& text) {
    float width = 0;
    for (const char letter : text) if (const Shape* shape = Find(letter)) width += shape->width + kGap;
    return width;
}

// Text of this height with a white edge around a dark one, inside `most`; from the left, or up to `x` from the right.
std::string Text(const std::string& text, float x, float middle, float height, float most, bool right, const char* color, const char* edge) {
    const float size = std::min(height / 14, most / std::max(Width(text), 1.0f));
    if (right) x -= Width(text) * size;
    std::string out;
    struct Line { const char* color; float width; };
    for (const Line& line : {Line{"#ffffff", 7.2f}, Line{edge, 4.6f}, Line{color, 2.6f}}) {
        float at = x;
        for (const char letter : text) {
            const Shape* shape = Find(letter);
            if (shape == nullptr) continue;
            const float thinner = letter == '%' && line.width < 7 ? 0.8f : 1.0f;
            char head[256];
            std::snprintf(head, sizeof head, "<g transform=\"translate(%.2f %.2f) scale(%.3f)\"><path fill=\"none\" stroke=\"%s\" stroke-width=\"%.2f\" stroke-linecap=\"round\" stroke-linejoin=\"round\" d=\"",
                          at + kGap / 2 * size, middle - 7 * size, size, line.color, line.width * thinner);
            out += std::string(head) + shape->path + "\"/></g>";
            at += (shape->width + kGap) * size;
        }
    }
    return out;
}
} // namespace

std::vector<uint8_t> Draw(const uint8_t* game, Kind kind, const Rows& rows, int scale) {
    const Canvas original = Decode(game);
    Canvas small = original;
    const auto& bands = kind == Kind::Easy ? kEasy : kStandard;
    std::string svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"320\" height=\"256\">";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Band band = bands[i];
        if (band.bottom == 0) continue;
        const int middle = (band.top + band.bottom) / 2;
        // Wipes the text. The background is even, up to the glow at the right, which is the same in a line without text there.
        const Pixel plain = original.at(kLeft - 1, i == 0 ? band.bottom - 3 : band.top + 3);
        const int clean = i == 0 ? band.bottom - 1 : band.top + 1;
        for (int x = kLeft - 1; x < kRight; ++x) {
            const bool glow = x >= 280;    // and there the round corners of the board are near
            const int up = glow && i == 0 ? 14 : kHalfText + 5, down = glow && i + 1 == rows.size() ? 14 : kHalfText + 5;
            for (int y = std::max(band.top, middle - up); y <= std::min(band.bottom, middle + down); ++y) small.at(x, y) = glow ? original.at(x, clean) : plain;
        }
        const auto keep = [&](int from, int to, int left, float size) {    // a piece of the game's text, moved to the left
            const int width = static_cast<int>(static_cast<float>(to - from) * size), half = static_cast<int>(kHalfText * size);
            for (int y = -half; y <= half; ++y)
                for (int x = 0; x < width; ++x) {
                    const int fromY = middle + static_cast<int>(static_cast<float>(y) / size);
                    if (fromY < band.top || fromY > band.bottom) continue;
                    small.at(left + x, middle + y) = original.at(from + static_cast<int>(static_cast<float>(x) / size), fromY);
                }
        };
        const auto y = static_cast<float>(middle);
        if (i == 1) keep(182, 284, 168, 0.8f);
        if (i == 2) keep(168, 209, 167, 1);
        if (i == 3) keep(188, 268, 167, 1);
        const bool stocks = i == 2;
        if (!rows[i].amount.empty())
            svg += Text(rows[i].amount, stocks ? 211.0f : 169.0f, y, stocks ? 23.0f : 24.0f, stocks ? 36.0f : 78.0f, false, stocks ? "#ff8a2b" : "#ffd23c", stocks ? "#c65a00" : "#4a3208");
        svg += Text(std::to_string(rows[i].percent) + "%", 304, y, 18, 52, true, "#17a34a", "#0a6b2c");
    }
    svg += "</svg>";

    std::vector<uint8_t> out(static_cast<std::size_t>(small.width) * small.height * scale * scale * 4);
    const int width = small.width * scale, height = small.height * scale;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            // Between the four nearest pixels, or the game's part looks like steps beside ours.
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(scale) - 0.5f, fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(scale) - 0.5f;
            const int x0 = static_cast<int>(fx + 1) - 1, y0 = static_cast<int>(fy + 1) - 1;
            const float right = fx - static_cast<float>(x0), down = fy - static_cast<float>(y0);
            for (std::size_t c = 0; c < 4; ++c) {
                const float top = static_cast<float>(small.at(x0, y0)[c]) * (1 - right) + static_cast<float>(small.at(x0 + 1, y0)[c]) * right;
                const float bottom = static_cast<float>(small.at(x0, y0 + 1)[c]) * (1 - right) + static_cast<float>(small.at(x0 + 1, y0 + 1)[c]) * right;
                out[(static_cast<std::size_t>(y) * width + x) * 4 + c] = static_cast<uint8_t>(top * (1 - down) + bottom * down + 0.5f);
            }
        }

    NSVGimage* image = nsvgParse(svg.data(), "px", 96);
    NSVGrasterizer* raster = image == nullptr ? nullptr : nsvgCreateRasterizer();
    if (raster != nullptr) {
        std::vector<uint8_t> text(out.size());
        nsvgRasterize(raster, image, 0, 0, static_cast<float>(scale), text.data(), width, height, width * 4);
        for (std::size_t i = 0; i < out.size(); i += 4)
            for (std::size_t c = 0; c < 3; ++c) out[i + c] = static_cast<uint8_t>((text[i + c] * text[i + 3] + out[i + c] * (255 - text[i + 3])) / 255);
        nsvgDeleteRasterizer(raster);
    }
    if (image != nullptr) nsvgDelete(image);
    return out;
}

} // namespace FsSlotBoard
