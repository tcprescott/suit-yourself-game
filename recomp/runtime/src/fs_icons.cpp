#include "fs_icons.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <SDL3/SDL_stdinc.h>
#include <aurora/aurora.h>
#include <dolphin/gx.h>
#include <aurora/texture.hpp>
#include <xxhash.h>

#include "fs_icon_art.h"
#include "fs_input.h"
#include "fs_map_icons.h"
#include "fs_slot_board.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsIcons {
namespace {
using FsIconArt::Picture;

using FsInput::kA, FsInput::kB, FsInput::kOne, FsInput::kTwo, FsInput::kMinus, FsInput::kPlus;
constexpr uint32_t kIa8 = GX_TF_IA8, kRgb5a3 = GX_TF_RGB5A3;

// A button inside a texture: what to clear, and the square inside it that the new icon fills. In texels.
struct Spot {
    uint32_t button;
    int x, y, width, height;
    int iconX, iconY, iconSize;
};

// The game's button textures, by the XXH64 of their contents.
struct Known {
    uint64_t hash;
    uint32_t width, height, format;
    std::vector<Spot> spots;
};

Spot Cell(uint32_t button, int x, int y) { return {button, x, y, 32, 32, x + 2, y + 2, 28}; }

const std::vector<Known>& KnownTextures() {
    static const std::vector<Known> known = [] {
        std::vector<Known> list;
        for (uint64_t hash : {0x0104228094aae1ecull, 0xa7060379f05b2b9aull})    // all six, for the help lines
            list.push_back({hash, 96, 64, kIa8, {Cell(kPlus, 0, 0), Cell(kMinus, 32, 0), Cell(kA, 64, 0),
                                                 Cell(kOne, 0, 32), Cell(kTwo, 32, 32), Cell(kB, 64, 32)}});
        // "A", and the "2" that means the same with the remote held sideways. The second picture is pressed down.
        for (uint64_t hash : {0xddd51e1937843c96ull, 0x2f7c64bda3408c9full, 0xe4f19286b9b677eeull, 0xa6260376001b1907ull})
            list.push_back({hash, 32, 64, kRgb5a3, {Cell(kA, 0, 0), {kA, 0, 32, 32, 32, 3, 35, 26}}});
        list.push_back({0x96a30f01fb20e190ull, 29, 22, kIa8, {{kB, 0, 0, 29, 22, 4, 0, 22}}});    // on Back buttons
        // "Press A" on the title screen, in each language. The number is the middle of the A.
        const std::pair<uint64_t, int> signs[] = {
            {0xd52b34e6af0f495full, 111}, {0xf191d186d02aa943ull, 111}, {0x27bed0dc6fdc5940ull, 244}, {0x96c5267580b38a25ull, 244},
            {0x879cf84d36a9b080ull, 275}, {0xe44cbba4a8843e92ull, 275}, {0x41f906e2760abbf9ull, 243}, {0x91b4a0aee4a4d94eull, 243},
            {0xf4c173b569d309d7ull, 235}, {0x2a0d23b3da12f185ull, 235}, {0x4064fdb4fed2106cull, 248}, {0xdafe58e455e1e831ull, 248},
        };
        for (const auto& [hash, middle] : signs)
            list.push_back({hash, 400, 50, kRgb5a3, {{kA, middle - 14, 10, 28, 30, middle - 14, 11, 28}}});
        return list;
    }();
    return known;
}

// The icons inside texts are letters of a font. Its sheets hold 8 by 7 of them; these are hashes of single ones.
constexpr uint32_t kSheet = 256;
constexpr int kLetterWidth = 31, kLetterHeight = 34;
constexpr std::pair<uint64_t, uint32_t> kLetters[] = {
    {0xba766425586daf06ull, kA}, {0x8eb9c14f161d1cd7ull, kB}, {0xa9e8506b97afcde1ull, kPlus}, {0x898c7acaa45c5b60ull, kMinus},
    {0x3d9648339d222959ull, kOne}, {0x7bd82b67168970deull, kTwo}};

// The texel at x, y of a 16-bit texture, which is stored in blocks of 4 by 4. Both bytes in the console's order.
const uint8_t* Texel(const uint8_t* data, uint32_t width, uint32_t x, uint32_t y) {
    const uint32_t blocks = (width + 3) / 4;
    return data + ((y / 4 * blocks + x / 4) * 16 + y % 4 * 4 + x % 4) * 2;
}

size_t TextureBytes(uint32_t width, uint32_t height) { return static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * 32; }

std::vector<Spot> FindLetters(const uint8_t* data) {
    std::vector<Spot> spots;
    std::array<uint8_t, kLetterWidth * kLetterHeight * 2> letter;
    for (int y = 1; y + kLetterHeight <= static_cast<int>(kSheet); y += kLetterHeight + 1) {
        for (int x = 1; x + kLetterWidth <= static_cast<int>(kSheet); x += kLetterWidth + 1) {
            for (int i = 0; i < kLetterWidth * kLetterHeight; ++i)
                std::memcpy(&letter[i * 2], Texel(data, kSheet, x + i % kLetterWidth, y + i / kLetterWidth), 2);
            const auto found = std::ranges::find(kLetters, XXH64(letter.data(), letter.size(), 0), &std::pair<uint64_t, uint32_t>::first);
            if (found != std::end(kLetters)) spots.push_back({found->second, x, y, kLetterWidth, kLetterHeight, x, y + 3, 28});
        }
    }
    return spots;
}

Picture Decode(const uint8_t* data, uint32_t width, uint32_t height, uint32_t format) {
    Picture picture(static_cast<int>(width), static_cast<int>(height));
    uint8_t* out = picture.rgba.data();
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x, out += 4) {
            const uint8_t* texel = Texel(data, width, x, y);
            const uint32_t value = texel[0] << 8 | texel[1];
            const auto channel = [value](int shift, uint32_t top) { return static_cast<uint8_t>((value >> shift & top) * 255 / top); };
            if (format == kIa8) {
                out[0] = out[1] = out[2] = texel[1];
                out[3] = texel[0];
            } else if (value & 0x8000) {
                out[0] = channel(10, 31), out[1] = channel(5, 31), out[2] = channel(0, 31), out[3] = 255;
            } else {
                out[0] = channel(8, 15), out[1] = channel(4, 15), out[2] = channel(0, 15), out[3] = channel(12, 7);
            }
        }
    }
    return picture;
}

// Enlarges as the graphics card would, so what is not replaced looks as before.
Picture Enlarge(const Picture& from, int scale) {
    if (scale == 1) return from;
    Picture to(from.width * scale, from.height * scale);
    struct Step { int first, second; uint32_t weight; };    // the weight of the second, of 256
    const auto steps = [scale](int size) {
        std::vector<Step> list;
        for (int i = 0; i < size * scale; ++i) {
            const float at = std::max((static_cast<float>(i) + 0.5f) / static_cast<float>(scale) - 0.5f, 0.0f);
            const int first = static_cast<int>(at);
            list.push_back({first, std::min(first + 1, size - 1), static_cast<uint32_t>((at - static_cast<float>(first)) * 256.0f)});
        }
        return list;
    };
    const auto columns = steps(from.width), rows = steps(from.height);
    uint8_t* out = to.rgba.data();
    for (const Step& row : rows) {
        const uint8_t* top = &from.rgba[static_cast<size_t>(row.first) * from.width * 4];
        const uint8_t* bottom = &from.rgba[static_cast<size_t>(row.second) * from.width * 4];
        for (const Step& column : columns) {
            for (int c = 0; c < 4; ++c) {
                const uint32_t a = top[column.first * 4 + c] * (256 - column.weight) + top[column.second * 4 + c] * column.weight;
                const uint32_t b = bottom[column.first * 4 + c] * (256 - column.weight) + bottom[column.second * 4 + c] * column.weight;
                *out++ = static_cast<uint8_t>((a * (256 - row.weight) + b * row.weight + 0x8000) >> 16);
            }
        }
    }
    return to;
}

// What stands on a key: SDL's names are too long for most special keys.
std::string KeyLabel(std::string name) {
    constexpr std::pair<std::string_view, std::string_view> kShort[] = {
        {"Return", FsIconArt::kEnter}, {"Enter", FsIconArt::kEnter}, {"Backspace", FsIconArt::kBackspace},
        {"Space", FsIconArt::kSpace}, {"Up", FsIconArt::kUp}, {"Down", FsIconArt::kDown}, {"Left", FsIconArt::kLeft},
        {"Right", FsIconArt::kRight}, {"Escape", "ESC"}, {"PageUp", "PGUP"}, {"PageDown", "PGDN"}, {"Delete", "DEL"},
        {"Insert", "INS"}, {"CapsLock", "CAPS"}, {"Numlock", "NUM"}, {"ScrollLock", "SCRL"}, {"PrintScreen", "PRT"},
        {"Application", "MENU"}, {"Command", "CMD"}, {"Option", "OPT"}, {"GUI", "WIN"},
    };
    for (std::string_view side : {"Left ", "Right ", "Keypad "})
        if (name.starts_with(side)) name.erase(0, side.size());
    const auto found = std::ranges::find(kShort, std::string_view(name), &std::pair<std::string_view, std::string_view>::first);
    if (found != std::end(kShort)) return std::string(found->second);
    for (char& c : name)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return name.size() <= 5 && FsIconArt::CanWrite(name) ? name : std::string();
}

// What the icon of a button shows. Empty when there is nothing to show; the game's own icon stays then.
struct Look {
    int mouse = 0;
    std::string label;
    FsIconArt::Icon::Shape shape = FsIconArt::Icon::Shape::Key;
    auto operator<=>(const Look&) const = default;
    bool Empty() const { return mouse == 0 && label.empty(); }
};

Look PadLook(const std::string& name) {
    using Shape = FsIconArt::Icon::Shape;
    constexpr std::pair<std::string_view, std::string_view> kSymbols[] = {
        {"Cross", FsIconArt::kCross}, {"Circle", FsIconArt::kCircle}, {"Square", FsIconArt::kSquare}, {"Triangle", FsIconArt::kTriangle},
        {"Start", FsIconArt::kStart}, {"Back", FsIconArt::kBack}, {"Up", FsIconArt::kUp}, {"Down", FsIconArt::kDown},
        {"Left", FsIconArt::kLeft}, {"Right", FsIconArt::kRight}};
    const auto symbol = std::ranges::find(kSymbols, std::string_view(name), &std::pair<std::string_view, std::string_view>::first);
    if (symbol != std::end(kSymbols)) return {0, std::string(symbol->second), Shape::Round};
    const bool shoulder = name.size() == 2 && !name.ends_with('S') && !name.ends_with('3');
    return {0, name, shoulder || name == "L" || name == "R" ? Shape::Shoulder : Shape::Round};
}

Look LookOf(uint32_t button) {
    const FsInput::Hint hint = FsInput::HintFor(button);
    if (hint.mouse != 0) return {hint.mouse, {}, FsIconArt::Icon::Shape::Mouse};
    if (!hint.pad.empty()) return PadLook(hint.pad);
    std::string label = KeyLabel(hint.key);
    return {0, label.empty() ? KeyLabel(hint.usKey) : std::move(label)};
}

const Picture& IconPicture(const Look& look, int size) {
    static std::map<std::pair<Look, int>, Picture> drawn;
    const auto [at, added] = drawn.try_emplace({look, size});
    if (added) {
        FsIconArt::Icon icon;
        icon.shape = look.shape;
        icon.label = look.label;
        icon.button = look.mouse;
        at->second = FsIconArt::Draw(icon, size);
    }
    return at->second;
}

// A texture of the game with buttons on it.
struct Replaced {
    aurora::texture::TextureSourceKey key;
    std::vector<Spot> spots;
    Picture original;
    Picture enlarged;    // original, at g_scale
    int scale = 0;
    Picture shown;       // Aurora reads it for as long as it is registered
    std::optional<aurora::texture::ReplacementRegistration> registration;
};
std::unordered_map<uint64_t, Replaced> g_replaced;    // by the hash of the contents

int g_scale = 1;    // pixels of ours for one of the game's
FsInput::Device g_device = FsInput::Device::Remote;
uint32_t g_keysVersion = 0;

void Show(Replaced& texture) {
    std::optional<aurora::texture::ReplacementRegistration> registration;
    Picture shown;
    if (Showing()) {
        if (texture.scale != g_scale) {
            texture.enlarged = Enlarge(texture.original, g_scale);
            texture.scale = g_scale;
        }
        shown = texture.enlarged;
        for (const Spot& spot : texture.spots) {
            const Look look = LookOf(spot.button);
            if (look.Empty()) continue;
            Place(shown, Picture(spot.width * g_scale, spot.height * g_scale), spot.x * g_scale, spot.y * g_scale);
            Place(shown, IconPicture(look, spot.iconSize * g_scale), spot.iconX * g_scale, spot.iconY * g_scale);
        }
        registration = aurora::texture::register_replacement(
            texture.key, {.bytes = shown.rgba, .width = static_cast<uint32_t>(shown.width), .height = static_cast<uint32_t>(shown.height),
                          .gxFormat = GX_TF_RGBA8_PC, .label = "button icons"});
    }
    if (texture.registration) aurora::texture::unregister_replacement(*texture.registration);
    texture.registration = std::move(registration);
    texture.shown = std::move(shown);
}

int WantedScale() {
    // The game's picture is 456 lines high. Icons get at least the pixels that the game is drawn with, and less
    // than twice as many, because textures without smaller copies look rough when they shrink further.
    const uint32_t height = aurora_get_window_size().fb_height;
    return std::clamp(static_cast<int>((height + 455) / 456), 1, 5);
}
} // namespace

bool Showing() { return g_device != FsInput::Device::Remote; }

void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format) {
    FsMapIcons::TextureUsed(address, width, height, format);
    FsSlotBoard::TextureUsed(address, width, height, format);
    const bool sheet = width == kSheet && height == kSheet && format == kRgb5a3;
    if (!sheet && std::ranges::none_of(KnownTextures(), [&](const Known& k) { return k.width == width && k.height == height && k.format == format; }))
        return;
    const size_t bytes = TextureBytes(width, height);
    const uint8_t* data = Memory::GetPointer(address, bytes);
    if (data == nullptr) return;

    // The game sets a texture up again for every draw, so only look closer when some of its pixels changed.
    std::array<uint8_t, 1024> sample;
    for (size_t i = 0; i < 32; ++i) std::memcpy(&sample[i * 32], data + (bytes / 32 * i & ~size_t{31}), 32);
    static std::unordered_map<uint32_t, std::pair<uint64_t, uint32_t>> seen;    // by address
    const std::pair<uint64_t, uint32_t> now{XXH64(sample.data(), sample.size(), 0), width << 16 | height};
    const auto [last, added] = seen.try_emplace(address, now);
    if (!added && last->second == now) return;
    last->second = now;

    const uint64_t hash = XXH64(data, bytes, 0);
    if (g_replaced.contains(hash)) return;
    std::vector<Spot> spots;
    if (sheet) {
        spots = FindLetters(data);
    } else {
        const auto known = std::ranges::find_if(KnownTextures(), [&](const Known& k) { return k.hash == hash && k.format == format; });
        if (known != KnownTextures().end()) spots = known->spots;
    }
    if (spots.empty()) return;
    Replaced& texture = g_replaced[hash];
    texture.key = {.textureHash = hash, .width = width, .height = height, .format = format};
    texture.spots = std::move(spots);
    texture.original = Decode(data, width, height, format);
    Show(texture);
}

void Update() {
    const int scale = WantedScale();
    const FsInput::Device device = FsInput::LastDevice();
    if (scale == g_scale && device == g_device && FsInput::KeysVersion() == g_keysVersion) return;
    g_scale = scale;
    g_device = device;
    g_keysVersion = FsInput::KeysVersion();
    for (auto& [hash, texture] : g_replaced) Show(texture);
}

} // namespace FsIcons
