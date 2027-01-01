#include "fs_map_icons.h"

#include <algorithm>
#include <array>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include <aurora/aurora.h>
#include <aurora/texture.hpp>
#include <dolphin/gx.h>
#include <xxhash.h>

#include "fs_guest.h"
#include "fs_map_art.h"
#include "memory.h"

namespace FsMapIcons {
namespace {
// The game's pictures of the map's icons, by the XXH64 of their contents: one for each language, and others for its
// own online mode. The bank and the arcade are the only icons that differ between languages.
struct Known {
    FsMapArt::Sheet sheet;
    std::vector<uint64_t> hashes;
};
const std::vector<Known> kKnown = {
    // 4:3
    {{64, 128, 12, 12, 14, 14},
     {0x654b534b924ea0abull, 0xa422fa7cd5602485ull, 0xe84e575ba408d92bull, 0xfbd6cd69f364bb8dull}},
    // 4:3
    {{96, 128, 12, 12, 14, 14},
     {0x42268b67db01d578ull}},
    // 4:3
    {{96, 132, 12, 12, 14, 14},
     {0x0edbd9483ea3678bull, 0x8a7e538d749e5373ull, 0xac3ec07d75e875d5ull, 0xfad5ea7a162e9163ull, 0xfc9c678366cbd87eull}},
    // 4:3, for boards more than 12 squares wide or high
    {{64, 128, 10, 10, 12, 12},
     {0x09d4f12f12fbe5aaull, 0x1cadce18d9098247ull, 0x406708779534e00bull, 0x50486f0728555194ull, 0x666aed7bb319d2a1ull,
      0xa4f4249c04f6d7f9ull, 0xca88d74da5dc3d7aull, 0xd8c536f15daee277ull, 0xe0ff2a38a0afe7f8ull, 0xe631f4f4339a43cbull}},
    // 16:9, for those boards
    {{64, 128, 8, 10, 10, 12},
     {0x07ca04c4e7ffe546ull, 0x3566a04223414499ull, 0x3f9dcf84fa3c7e38ull, 0x6749f6d12cbaa686ull, 0xa11fa997e3cffdf4ull,
      0xc6159a2b1a21a89bull, 0xcc9603a14f0ff5c0ull, 0xde7782a759a46db3ull, 0xf50ed73ac8d223f0ull, 0xf75886a01b6f72b5ull}},
    // 16:9
    {{64, 128, 9, 12, 11, 14},
     {0x1f63c8a6c92329adull, 0x3f33e2ea195a21e5ull, 0x4487c8419fb3427dull, 0x6a862616e470f838ull, 0xf766c35906515965ull}},
    // 16:9
    {{64, 132, 9, 12, 11, 14},
     {0x4b612c46d12e19ddull, 0x6414543e12d169d9ull, 0xa491d602236f5750ull, 0xc55d2844c96199cfull, 0xf1d02c4a0805ed37ull}},
};

struct Replaced {
    const FsMapArt::Sheet* sheet = nullptr;
    std::vector<uint8_t> shown;    // Aurora reads it for as long as it is registered
    std::optional<aurora::texture::ReplacementRegistration> registration;
};
std::unordered_map<uint64_t, Replaced> g_replaced;    // by the hash of the contents
int g_scale = 0;    // pixels of ours for one row of the game's

int WantedScale() {
    // The game's picture is 456 lines high. Icons get at least the pixels that the game is drawn with, and less than
    // twice as many, because textures without smaller copies look rough when they shrink further.
    return std::clamp(static_cast<int>((aurora_get_window_size().fb_height + 455) / 456), 1, 8);
}

void Show(uint64_t hash, Replaced& texture) {
    const FsMapArt::Sheet& sheet = *texture.sheet;
    // Icons are square on the screen, also where the game stores them narrower.
    const int scaleX = (g_scale * sheet.smallHeight + sheet.smallWidth - 1) / sheet.smallWidth;
    std::vector<uint8_t> shown = FsMapArt::Draw(sheet, scaleX, g_scale);
    const aurora::texture::TextureSourceKey key = {.textureHash = hash, .width = static_cast<uint32_t>(sheet.width),
                                                   .height = static_cast<uint32_t>(sheet.height), .format = GX_TF_RGB5A3};
    // Ahead of texture packs, which are registered with a lower priority.
    auto registration = aurora::texture::register_replacement(
        key, {.bytes = shown, .width = static_cast<uint32_t>(sheet.width * scaleX), .height = static_cast<uint32_t>(sheet.height * g_scale),
              .gxFormat = GX_TF_RGBA8_PC, .label = "map icons"});
    if (texture.registration) aurora::texture::unregister_replacement(*texture.registration);
    texture.registration = std::move(registration);
    texture.shown = std::move(shown);
}
} // namespace

void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format) {
    if (format != GX_TF_RGB5A3 || std::ranges::none_of(kKnown, [&](const Known& k) {
            return static_cast<uint32_t>(k.sheet.width) == width && static_cast<uint32_t>(k.sheet.height) == height;
        }))
        return;
    const size_t bytes = static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * 32;
    const uint8_t* data = Memory::GetPointer(address, bytes);
    if (data == nullptr) return;

    // The game sets a texture up again for every draw, so only look closer when some of its pixels changed.
    std::array<uint8_t, 1024> sample;
    for (size_t i = 0; i < 32; ++i) std::copy_n(data + (bytes / 32 * i & ~size_t{31}), 32, &sample[i * 32]);
    static std::unordered_map<uint32_t, std::pair<uint64_t, uint32_t>> seen;    // by address
    const std::pair<uint64_t, uint32_t> now{XXH64(sample.data(), sample.size(), 0), width << 16 | height};
    const auto [last, added] = seen.try_emplace(address, now);
    if (!added && last->second == now) return;
    last->second = now;

    const uint64_t hash = XXH64(data, bytes, 0);
    if (g_replaced.contains(hash)) return;
    const auto known = std::ranges::find_if(kKnown, [&](const Known& k) { return std::ranges::find(k.hashes, hash) != k.hashes.end(); });
    if (known == kKnown.end()) return;
    if (g_scale == 0) g_scale = WantedScale();
    Replaced& texture = g_replaced[hash];
    texture.sheet = &known->sheet;
    Show(hash, texture);
}

void Update() {
    if (g_replaced.empty() || WantedScale() == g_scale) return;
    g_scale = WantedScale();
    for (auto& [hash, texture] : g_replaced) Show(hash, texture);
}

void ChooseIcons(uint32_t map) {
    using namespace FsGuest;
    constexpr uint8_t kBoomSquare = 0x0D, kEventSquare = 0x2E, kArrivalSquare = 0x22;    // square types
    // For an arrival square, where a one-way door leads to, the game draws a place outside its picture and so nothing. Ours is black there.
    const uint32_t pane = Memory::Read32(map + 0x50);            // Game::MiniMapMap::DrawPane
    if (pane == 0) return;
    const uint32_t count = std::min<uint32_t>(Memory::Read32(kPlaceNum), kPlaceCount);
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t type = Memory::Read8(kPlaces + i * kPlaceSize + kPlaceType);
        if (type == kBoomSquare || type == kEventSquare || type == kArrivalSquare)
            Memory::Write8(pane + 0x108 + i * 0x28, type == kBoomSquare ? FsMapArt::kBoom : type == kEventSquare ? FsMapArt::kEvent : FsMapArt::kNothing);
    }
}

} // namespace FsMapIcons
