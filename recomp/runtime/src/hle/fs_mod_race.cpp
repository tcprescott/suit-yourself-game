// The event arcade_setting for Slurpodrome: what the winning slime and the gold on the way give.
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#include "fs_mod_arcade.h"

#include <array>
#include <cctype>
#include <string>

#include "fs_mod_arcade_words.h"

namespace FsMods::Slurpodrome {
namespace {
// Four numbers beside the code, for Standard and Easy Rules: gold in a chest, and the prize for each level.
constexpr uint32_t kChestGold = 0x8081B39Cu, kPrize = 0x8081B3A4u;
constexpr std::array<uint32_t, 2> kPrizeTexts{0xDEDu, 0xDF4u};    // "a prize of 100<g> x level"

// Puts another number in front of the first sign for gold that has one.
std::string WithAmount(std::string text, int32_t amount) {
    for (std::size_t sign = 0; (sign = text.find("<g>", sign)) != std::string::npos; ++sign) {
        std::size_t from = sign;
        while (from > 0 && std::isdigit(static_cast<unsigned char>(text[from - 1]))) --from;
        if (from != sign) return text.replace(from, sign - from, std::to_string(amount));
    }
    return text;
}
} // namespace

void Change() {
    static const std::array<uint32_t, 4> originals{Memory::Read32(kChestGold), Memory::Read32(kChestGold + 4), Memory::Read32(kPrize), Memory::Read32(kPrize + 4)};
    PutMessagesBack();
    const uint32_t rules = Memory::Read32(kEasyRules) != 0 ? 1 : 0;
    int32_t chest = static_cast<int32_t>(originals[rules]), prize = static_cast<int32_t>(originals[2 + rules]);
    if (ArcadeSettings mods; mods.on()) {
        chest = mods.ask("slurpodrome_chest_gold", chest, 9999);
        const int32_t before = prize;
        prize = mods.ask("slurpodrome_prize_per_level", prize, 99999);
        WriteLog();
        if (prize != before)
            if (const std::string text = MessageNow(kPrizeTexts[rules]); !text.empty()) SetMessageForNow(kPrizeTexts[rules], WithAmount(text, prize));
    }
    Memory::Write32(kChestGold + rules * 4, static_cast<uint32_t>(chest));
    Memory::Write32(kPrize + rules * 4, static_cast<uint32_t>(prize));
}

} // namespace FsMods::Slurpodrome
