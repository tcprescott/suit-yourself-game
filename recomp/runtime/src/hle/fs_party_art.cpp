// The game's own small pictures for the phones: the suits, the squares, the characters' faces. They are read from the
// player's disc and only ever sent to the phones in the room. Never save or ship them. A phone gets plain pixels, not
// an image file, so it has nothing to decode that could be made to misbehave.
#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "fs_guest.h"
#include "fs_party.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsParty {
namespace {

using Bytes = std::vector<uint8_t>;

uint32_t Big(const Bytes& from, size_t at, int count) {    // 0 beyond the end
    uint32_t value = 0;
    for (int i = 0; i < count; ++i) value = value << 8 | (at + static_cast<size_t>(i) < from.size() ? from[at + static_cast<size_t>(i)] : 0u);
    return value;
}

Bytes Read(const std::string& name) {
    std::ifstream file(RuntimeConfigFile::ResolvedDvdRoot() / "files" / "game" / name, std::ios::binary);
    return Bytes{std::istreambuf_iterator<char>(file), {}};
}

// Where a file whose name ends in `name` starts in an archive (U8), or 0.
size_t Find(const Bytes& archive, std::string_view name) {
    if (Big(archive, 0, 4) != 0x55AA382D) return 0;
    const size_t root = Big(archive, 4, 4), count = Big(archive, root + 8, 4), names = root + count * 12;
    if (count > 10000 || names > archive.size()) return 0;
    for (size_t i = 1; i < count; ++i) {
        const size_t entry = root + i * 12;
        if (Big(archive, entry, 1) != 0) continue;
        const size_t from = names + Big(archive, entry + 1, 3);
        if (from >= archive.size()) continue;
        const auto end = std::find(archive.begin() + static_cast<std::ptrdiff_t>(from), archive.end(), uint8_t{0});
        const std::string found(archive.begin() + static_cast<std::ptrdiff_t>(from), end);
        if (found.ends_with(name)) return Big(archive, entry + 4, 4);
    }
    return 0;
}

struct Picture {
    size_t width = 0, height = 0;
    std::vector<uint16_t> pixels;    // the Wii's RGB5A3
};

// The first picture of a TPL file, which must be in RGB5A3 or RGB565: all that we want are.
Picture Take(const Bytes& archive, size_t at) {
    if (at == 0 || Big(archive, at, 4) != 0x0020AF30) return {};
    const size_t head = at + Big(archive, at + Big(archive, at + 8, 4), 4);
    Picture picture{Big(archive, head + 2, 2), Big(archive, head, 2), {}};
    const uint32_t format = Big(archive, head + 4, 4);
    size_t from = at + Big(archive, head + 8, 4);
    if (picture.width == 0 || picture.width > 128 || picture.height == 0 || picture.height > 128 || (format != 4 && format != 5)) return {};
    picture.pixels.resize(picture.width * picture.height);
    for (size_t top = 0; top < picture.height; top += 4)
        for (size_t left = 0; left < picture.width; left += 4)
            for (size_t i = 0; i < 16; ++i, from += 2) {
                const size_t x = left + i % 4, y = top + i / 4;
                if (x >= picture.width || y >= picture.height) continue;
                const uint32_t color = Big(archive, from, 2);
                picture.pixels[y * picture.width + x] = static_cast<uint16_t>(format == 5 ? color : 0x8000 | (color >> 1 & 0x7FE0) | (color & 0x1F));
            }
    return picture;
}

// Half the size, for one that would not fit in a message.
Picture Halve(const Picture& from) {
    Picture half{from.width / 2, from.height / 2, {}};
    for (size_t y = 0; y < half.height; ++y)
        for (size_t x = 0; x < half.width; ++x) {
            std::array<uint32_t, 4> sum{};    // red, green and blue times alpha, and alpha, all up to 255
            for (size_t i = 0; i < 4; ++i) {
                const uint32_t c = from.pixels[(y * 2 + i / 2) * from.width + x * 2 + i % 2];
                const bool solid = (c & 0x8000) != 0;
                const uint32_t alpha = solid ? 255 : (c >> 12 & 7) * 255 / 7;
                for (uint32_t part = 0; part < 3; ++part) sum[part] += alpha * (solid ? (c >> (10 - part * 5) & 31) * 255 / 31 : (c >> (8 - part * 4) & 15) * 17);
                sum[3] += alpha;
            }
            const auto part = [&](size_t i, uint32_t most) { return sum[3] == 0 ? 0 : (sum[i] / sum[3] * most + 127) / 255; };
            half.pixels.push_back(static_cast<uint16_t>(sum[3] == 4 * 255 ? 0x8000 | part(0, 31) << 10 | part(1, 31) << 5 | part(2, 31)
                                                                         : (sum[3] / 4 * 7 + 127) / 255 << 12 | part(0, 15) << 8 | part(1, 15) << 4 | part(2, 15)));
        }
    return half;
}

std::string Message(const std::string& name, Picture picture) {
    if (picture.width > 64 || picture.height > 64) picture = Halve(picture);
    std::string out = "{\"t\":\"art\",\"name\":\"" + name + "\",\"w\":" + std::to_string(picture.width) + ",\"h\":" + std::to_string(picture.height) + ",\"d\":\"";
    constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Bytes bytes;
    for (const uint16_t pixel : picture.pixels) bytes.push_back(static_cast<uint8_t>(pixel >> 8)), bytes.push_back(static_cast<uint8_t>(pixel));
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const uint32_t three = Big(bytes, i, 3);
        for (size_t j = 0; j < 4; ++j) out += i + j > bytes.size() ? '=' : kLetters[three >> (18 - j * 6) & 63];
    }
    return out + "\"}";
}

// In the order of the game's own table of characters (0x80420FF5).
constexpr std::array<const char*, 26> kFaces = {"mro", "lig", "pch", "yss", "cpa", "knp", "dkk", "wro", "wlg", "dzy", "ctr", "ddk", "cpj",
                                                "slm", "pdn", "krf", "ygs", "kkr", "mmj", "bnk", "aln", "hsn", "zsc", "ruo", "snd", "red"};

} // namespace

const std::vector<std::string>& Art() {
    static const std::vector<std::string> all = [] {
        std::vector<std::string> messages;
        const auto add = [&](const std::string& name, const Bytes& archive, const std::string& file) {
            if (Picture picture = Take(archive, Find(archive, file)); !picture.pixels.empty()) messages.push_back(Message(name, std::move(picture)));
        };
        const Bytes board = Read("game_board.arc");
        for (int i = 0; i <= 30; ++i) {
            const std::string number = std::to_string(i);
            add("m" + number, board, "ui_mark_" + (i < 10 ? "0" + number : number) + (i == 27 ? "_ja.tpl" : ".tpl"));
        }
        add("dice", board, "ui_dice_emblem01.tpl");
        add("shop", Read("game_sequence.arc"), "ui_menu_n_icon06.tpl");
        for (size_t i = 0; i < kFaces.size(); ++i) add("f" + std::to_string(i), Read(std::string("ui_game_f_") + kFaces[i] + ".arc"), "1.tpl");
        size_t bytes = 0;
        for (const std::string& message : messages) bytes += message.size();
        RT_LOG(RT_TAG_RUNTIME) << "Party mode: " << messages.size() << " pictures for the phones, " << bytes / 1024 << " KB" << std::endl;
        return messages;
    }();
    return all;
}

std::string ArtOfSquare(int square) {
    const uint8_t type = Memory::Read8(FsGuest::kPlaces + static_cast<uint32_t>(square) * FsGuest::kPlaceSize + FsGuest::kPlaceType);
    // From type 1, the bank, on. -1: none.
    constexpr std::array<int8_t, 0x23> kMarks = {27, 20, 0, 1, 2, 3, 0, 1, 2, 3, 4, 5, 6, 8, -1, 7, 22, 21, 9, 10, 11, 12, 13, 14, -1, -1, -1, 17, 28, 29, 30, 19, 19, 17, 18};
    if (type == 0 || type == 0x30) return "shop";
    return type <= kMarks.size() && kMarks[type - 1u] >= 0 ? "m" + std::to_string(kMarks[type - 1u]) : "";
}

} // namespace FsParty
