// Mods that change how the game looks: the colors of players, and how the die is thrown.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_mod_looks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_mods_shared.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsModLooks {
using namespace FsMods;
namespace {
// The 16 colors, each as red, green, blue and opacity. The game has them twice, and only purple differs.
const std::vector<std::string> kColors = {"red", "blue", "yellow", "green", "white", "navy", "lime", "pink", "amber", "orange",
                                          "dark_green", "brown", "violet", "purple", "light_blue", "crimson"};
constexpr std::array<uint32_t, 2> kColorTables{0x80417768u, 0x804177ACu};
// Four colors for each character: the number of the color, and how much they like it.
constexpr uint32_t kCharacterColors = 0x80427B98u;
constexpr std::size_t kPlaces = 4;

struct Own {    // the game's own
    std::array<std::array<uint32_t, 16>, 2> colors;
    std::array<std::array<uint16_t, kPlaces>, kCharacterCount> characters;
};
std::optional<Own> g_own;

uint32_t CharacterColorAt(std::size_t character, std::size_t place) {
    return kCharacterColors + static_cast<uint32_t>(character * kPlaces + place) * 4;
}

std::string InWords(uint32_t color) {
    std::string text = "#";
    for (int shift = 28; shift >= 8; shift -= 4) text += "0123456789ABCDEF"[color >> shift & 15];
    return text;
}
// "#274C92", or the same color as before if it is anything else.
uint32_t Read(const std::string& text, uint32_t before) {
    uint32_t color = 0;
    if (text.size() != 7 || text[0] != '#') return before;
    const auto [end, error] = std::from_chars(text.data() + 1, text.data() + 7, color, 16);
    return error == std::errc() && end == text.data() + 7 ? color << 8 | (before & 0xFF) : before;
}

int32_t Look(const char* name, int32_t number, int32_t high) {
    auto* host = Listeners("look");
    if (!host) return number;
    number = host->number("look", {std::string(name)}, number, 0, high);
    WriteLog();
    return number;
}
} // namespace

void ChangeColors() {
    if (!g_own) {
        g_own.emplace();
        for (std::size_t table = 0; table < kColorTables.size(); ++table)
            for (std::size_t i = 0; i < kColors.size(); ++i) g_own->colors[table][i] = Memory::Read32(kColorTables[table] + static_cast<uint32_t>(i) * 4);
        for (std::size_t character = 0; character < kCharacterCount; ++character)
            for (std::size_t place = 0; place < kPlaces; ++place) g_own->characters[character][place] = Memory::Read16(CharacterColorAt(character, place));
    }
    auto* host = Listeners("color");
    for (std::size_t table = 0; table < kColorTables.size(); ++table) {
        for (std::size_t i = 0; i < kColors.size(); ++i) {
            const uint32_t own = g_own->colors[table][i];
            Memory::Write32(kColorTables[table] + static_cast<uint32_t>(i) * 4, host ? Read(host->text("color", {kColors[i]}, InWords(own), 7), own) : own);
        }
    }
    host = Listeners("character_color");
    for (std::size_t character = 0; character < kCharacterCount; ++character) {
        for (std::size_t place = 0; place < kPlaces; ++place) {
            uint16_t color = g_own->characters[character][place];
            if (host && color < kColors.size()) {
                const auto name = host->choice("character_color", {CharacterNames()[character], place + 1.0}, kColors[color], kColors);
                color = static_cast<uint16_t>(std::find(kColors.begin(), kColors.end(), name) - kColors.begin());
            }
            Memory::Write16(CharacterColorAt(character, place), color);
        }
    }
    WriteLog();
}

// Game::Dice::Throw(unsigned long): how the die flies. The number is known already.
extern "C" void FS_DiceThrow(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8010126Cu);
    if (Listeners("look") == nullptr) return (*next)(ctx);
    // The game throws it straight when it is told to hurry, which it looks up in the settings.
    constexpr uint32_t kPace = 0x22D;
    constexpr uint8_t kHurry = 2;
    const uint32_t dice = ctx->gpr[3], number = ctx->gpr[4];
    uint32_t settings;
    {
        const FsGuest::Stack stack(ctx);
        settings = FsGuest::Call(ctx, 0x800113F0, {});    // Flag::Volatile::Get
    }
    ctx->gpr[3] = dice;
    ctx->gpr[4] = number;
    const uint8_t pace = Memory::Read8(settings + kPace);
    if (Look("dice_straight", pace == kHurry, 1) != 0) Memory::Write8(settings + kPace, kHurry);
    else if (pace == kHurry) Memory::Write8(settings + kPace, 0);
    (*next)(ctx);
    Memory::Write8(settings + kPace, pace);
    const uint32_t spin = dice + 0x104;
    const auto before = static_cast<int32_t>(std::bit_cast<float>(Memory::Read32(spin)));
    const int32_t after = Look("dice_spin", before, 2000);
    if (after != before) Memory::Write32(spin, std::bit_cast<uint32_t>(static_cast<float>(after)));
}
REGISTER_NATIVE_WRAPPER_AS(0xF010126C, FS_DiceThrow, "FS_DiceThrow");
} // namespace FsModLooks
