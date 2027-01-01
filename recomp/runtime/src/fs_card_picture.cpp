#include "fs_card_picture.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string_view>

#include "boardfile/media.h"

namespace FsCardPicture {
namespace {
using Bytes = std::vector<uint8_t>;
struct Color { int r, g, b; };

// Reads that answer 0 past the end, so that a damaged file cannot make us read other memory.
uint32_t U8(const Bytes& data, size_t at) { return at < data.size() ? data[at] : 0; }
uint32_t U16(const Bytes& data, size_t at) { return U8(data, at) << 8 | U8(data, at + 1); }
uint32_t U32(const Bytes& data, size_t at) { return U16(data, at) << 16 | U16(data, at + 2); }

// The texture of that name in a BRRES file, as the offset of its TEX0, or 0.
size_t FindTexture(const Bytes& file, std::string_view name) {
    if (file.size() < 0x40 || std::memcmp(file.data(), "bres", 4) != 0) return 0;
    const size_t groups = U16(file, 12) + 8;
    for (uint32_t i = 1; i <= std::min<uint32_t>(U32(file, groups + 4), 16); ++i) {
        const size_t group = groups + U32(file, groups + 8 + i * 16 + 12);
        const uint32_t count = std::min<uint32_t>(U32(file, group + 4), 4096);
        for (uint32_t j = 1; j <= count; ++j) {
            const size_t entry = group + U32(file, group + 8 + j * 16 + 12);
            if (U32(file, entry) != 0x54455830) break;    // "TEX0"; other groups hold models and so on
            const size_t text = group + U32(file, group + 8 + j * 16 + 8);
            if (text + name.size() < file.size() && file[text + name.size()] == 0 &&
                std::memcmp(file.data() + text, name.data(), name.size()) == 0)
                return entry;
        }
    }
    return 0;
}

Color From565(uint32_t value) {
    const int r = value >> 11 & 31, g = value >> 5 & 63, b = value & 31;
    return {r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2};
}
} // namespace

FsIconArt::Picture SuitYourself(const std::vector<uint8_t>& art) {
    const Bytes file = boardfile::unpack(art, 0x400000);    // a board's shared art is about 3 MB
    const size_t texture = FindTexture(file, "obj_mark_card01");
    const size_t pixels = texture + U32(file, texture + 0x10);
    constexpr size_t side = 128;
    if (texture == 0 || U32(file, texture + 0x1C) != (side << 16 | side) || U32(file, texture + 0x20) != 14 ||
        pixels + side * side / 2 > file.size())
        return {};

    FsIconArt::Picture out(side, side);
    for (size_t y = 0; y < side; ++y)
        for (size_t x = 0; x < side; ++x) {
            // CMPR: blocks of 8x8 pixels, each made of four of 4x4.
            const size_t block = pixels + (y / 8 * (side / 8) + x / 8) * 32 + (y % 8 / 4 * 2 + x % 8 / 4) * 8;
            const uint32_t high = U16(file, block), low = U16(file, block + 2);
            const Color a = From565(high), b = From565(low);
            const auto mix = [&](int m, int n) {
                return Color{(m * a.r + n * b.r) / (m + n), (m * a.g + n * b.g) / (m + n), (m * a.b + n * b.b) / (m + n)};
            };
            const uint32_t pick = U8(file, block + 4 + y % 4) >> (6 - x % 4 * 2) & 3;
            const Color c = pick < 2 ? (pick == 0 ? a : b) : high <= low ? mix(1, 1) : pick == 2 ? mix(2, 1) : mix(1, 2);
            // The card lies on grey. Cut it out along its edge, a rectangle with round corners.
            constexpr float middleX = 64.0f, middleY = 63.75f, halfX = 46.5f, halfY = 61.75f, round = 7.0f;
            const float dx = std::max(std::fabs(static_cast<float>(x) + 0.5f - middleX) - (halfX - round), 0.0f);
            const float dy = std::max(std::fabs(static_cast<float>(y) + 0.5f - middleY) - (halfY - round), 0.0f);
            const float inside = std::clamp(round + 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
            uint8_t* to = &out.rgba[(y * side + x) * 4];
            to[0] = static_cast<uint8_t>(c.r), to[1] = static_cast<uint8_t>(c.g), to[2] = static_cast<uint8_t>(c.b);
            to[3] = static_cast<uint8_t>(inside * 255.0f + 0.5f);
        }
    return out;
}

FsIconArt::Picture Shrink(const FsIconArt::Picture& from, int size) {
    if (from.width == 0 || size <= 0 || size >= from.width) return from;
    FsIconArt::Picture out(size, size);
    const float scale = static_cast<float>(from.width) / static_cast<float>(size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            // Each new pixel is the average of what it covers, counting pixels at its edge in part.
            const float x0 = static_cast<float>(x) * scale, y0 = static_cast<float>(y) * scale;
            float sum[3] = {}, alpha = 0;
            for (int v = static_cast<int>(y0); v < from.height && static_cast<float>(v) < y0 + scale; ++v)
                for (int u = static_cast<int>(x0); u < from.width && static_cast<float>(u) < x0 + scale; ++u) {
                    const float fu = static_cast<float>(u), fv = static_cast<float>(v);
                    const float part = (std::min(fu + 1, x0 + scale) - std::max(fu, x0)) *
                                       (std::min(fv + 1, y0 + scale) - std::max(fv, y0));
                    const uint8_t* c = &from.rgba[static_cast<size_t>(v * from.width + u) * 4];
                    const float weight = part * static_cast<float>(c[3]);
                    for (int i = 0; i < 3; ++i) sum[i] += weight * static_cast<float>(c[i]);
                    alpha += weight;
                }
            uint8_t* to = &out.rgba[static_cast<size_t>(y * size + x) * 4];
            for (int i = 0; i < 3 && alpha > 0; ++i) to[i] = static_cast<uint8_t>(std::min(sum[i] / alpha + 0.5f, 255.0f));
            to[3] = static_cast<uint8_t>(std::min(alpha / (scale * scale) + 0.5f, 255.0f));
        }
    return out;
}
} // namespace FsCardPicture
