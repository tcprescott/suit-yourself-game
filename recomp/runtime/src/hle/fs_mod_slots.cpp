// The event arcade_setting for Round the Blocks: what a line of each picture gives, how likely it is, and the game's own
// words about both. Addresses are Fortune Street USA's (ST7E01 rev 0).
#include "fs_mod_arcade.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>

#include "abi_bridge.h"
#include "fs_mod_arcade_words.h"
#include "fs_slot_board.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsMods::RoundTheBlocks {
namespace {
constexpr uint32_t kCubes = 9, kFaces = 9;
constexpr uint32_t kLines = 0x80416798u, kLineCount = 8;    // three cubes for each line
// In Game::Slot::System
constexpr uint32_t kGiven = 0x3Cu, kGivenStocks = 0x40u, kResultTexts = 0x6Cu, kResultAmounts = 0xECu, kResultTextCount = 32;
constexpr uint32_t kPictures = 0x26Cu, kStops = 0x3F8u, kLinesOf = 0x43Cu;

// The pictures, by their numbers on the cubes.
enum Picture : uint32_t { kCash, kCard, kStocks, kWarp, kSevens, kPictureCount };
constexpr std::array<const char*, kPictureCount> kChanceNames{"round_the_blocks_cash_percent", "round_the_blocks_cards_percent",
    "round_the_blocks_stocks_percent", "round_the_blocks_warp_percent", "round_the_blocks_sevens_percent"};

using Cubes = std::array<std::array<uint32_t, kFaces>, kCubes>;
using Stops = std::array<uint32_t, kCubes>;

// What mods made of the game that is open, if they changed anything.
struct Changes {
    int32_t cash, stocks, sevens;                   // for one line
    std::array<int32_t, kPictureCount> percent;
    bool otherAmounts, otherChances;
};
std::optional<Changes> g_changes;

Cubes ReadCubes(uint32_t system) {
    Cubes cubes{};
    for (uint32_t cube = 0; cube < kCubes; ++cube)
        for (uint32_t face = 0; face < kFaces; ++face) cubes[cube][face] = Memory::Read32(system + kPictures + (cube * kFaces + face) * 4);
    return cubes;
}

// The pictures that have a line, one bit for each.
uint32_t LinesOf(const std::array<uint32_t, kCubes>& shown) {
    uint32_t found = 0;
    for (uint32_t line = 0; line < kLineCount; ++line) {
        const auto at = [line, &shown](uint32_t i) { return shown[std::min<uint32_t>(Memory::Read8(kLines + line * 3 + i), kCubes - 1)]; };
        if (at(0) == at(1) && at(1) == at(2)) found |= 1u << at(0);
    }
    return found;
}

// How likely at least one line of a picture is: every cube stops at each of its faces equally often.
int32_t Percent(const Cubes& cubes, uint32_t picture) {
    double chance = 0;
    for (uint32_t showing = 0; showing < 1u << kCubes; ++showing) {
        std::array<uint32_t, kCubes> shown{};
        double here = 1;
        for (uint32_t cube = 0; cube < kCubes; ++cube) {
            const double share = static_cast<double>(std::count(cubes[cube].begin(), cubes[cube].end(), picture)) / kFaces;
            const bool shows = (showing >> cube & 1) != 0;
            shown[cube] = shows ? 0 : cube + 1;     // others count as different from each other
            here *= shows ? share : 1 - share;
        }
        if (here > 0 && (LinesOf(shown) & 1) != 0) chance += here;
    }
    return chance > 0 ? std::max(1, static_cast<int32_t>(std::lround(chance * 100))) : 0;
}

void Explain(const Changes& changes) {
    struct Prize { uint32_t text; Picture picture; };
    constexpr std::array kPrizes{Prize{0xD7B, kCash}, Prize{0xD7C, kCash}, Prize{0xD7D, kCard}, Prize{0xD7E, kStocks}, Prize{0xD7F, kWarp},
                                 Prize{0xD80, kWarp}, Prize{0xD83, kSevens}};
    for (const Prize& prize : kPrizes)
        ShowPercent(prize.text, changes.percent[prize.picture]);
    if (!changes.otherAmounts) return;
    for (const uint32_t won : {0xD90u, 0xD97u}) HideBrackets(won);    // "5 stocks x your level" isn't true any more
}
} // namespace

void Ask(uint32_t system) {
    g_changes.reset();
    PutMessagesBack();
    FsSlotBoard::ShowGames();
    ArcadeSettings mods;
    if (!mods.on()) return;
    const bool easy = Memory::Read32(kEasyRules) != 0;
    const int32_t level = mods.level();
    Changes after{50 * level, 5 * level, 500 * level, {}, false, false};
    after.cash = mods.ask("round_the_blocks_cash", 50 * level, kMostCash);
    if (!easy) after.stocks = mods.ask("round_the_blocks_stocks", 5 * level, 99);
    after.sevens = mods.ask("round_the_blocks_sevens", 500 * level, kMostCash);
    after.otherAmounts = after.cash != 50 * level || after.stocks != 5 * level || after.sevens != 500 * level;
    const Cubes cubes = ReadCubes(system);
    int32_t left = 100;
    for (uint32_t picture = 0; picture < kPictureCount; ++picture) {
        if (easy && picture == kStocks) continue;    // There are none in Easy Rules.
        const int32_t before = Percent(cubes, picture);
        const int32_t wanted = mods.ask(kChanceNames[picture], before, 100);
        after.otherChances = after.otherChances || wanted != before;
        after.percent[picture] = std::min(wanted, left);
        left -= after.percent[picture];
    }
    WriteLog();
    if (!after.otherAmounts && !after.otherChances) return;
    g_changes = after;
    Explain(after);
    const auto gold = [](int32_t amount) { return std::to_string(amount) + "G"; };
    const auto& percent = after.percent;
    FsSlotBoard::Show({{{gold(after.sevens), percent[kSevens]}, {"", percent[kWarp]}, {std::to_string(after.stocks), percent[kStocks]},
                        {"", percent[kCard]}, {gold(after.cash), percent[kCash]}}});
}

void Change(uint32_t system) {
    if (!g_changes || !g_changes->otherChances) return;
    // The faces the game drew are the same on every computer, so whatever is worked out from them is too.
    const Cubes cubes = ReadCubes(system);
    uint64_t number = 0;
    for (uint32_t cube = 0; cube < kCubes; ++cube) number = number * kFaces + Memory::Read32(system + kStops + cube * 4);
    const auto next = [&number] {
        uint64_t z = number += 0x9E3779B97F4A7C15u;
        z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9u;
        z = (z ^ z >> 27) * 0x94D049BB133111EBu;
        return z ^ z >> 31;
    };
    // First which picture gets lines, if any, and then stops that show those and no others.
    int32_t drawn = static_cast<int32_t>(next() % 100);
    uint32_t wanted = 0;
    for (uint32_t picture = 0; picture < kPictureCount && wanted == 0; ++picture) {
        if (drawn < g_changes->percent[picture]) wanted = 1u << picture;
        drawn -= g_changes->percent[picture];
    }
    for (int tries = 0; tries < 100000; ++tries) {
        Stops stops{};
        std::array<uint32_t, kCubes> shown{};
        for (uint32_t cube = 0; cube < kCubes; ++cube) {
            stops[cube] = static_cast<uint32_t>(next() % kFaces);
            shown[cube] = cubes[cube][stops[cube]];
        }
        if (LinesOf(shown) != wanted) continue;
        for (uint32_t cube = 0; cube < kCubes; ++cube) Memory::Write32(system + kStops + cube * 4, stops[cube]);
        return;
    }
}

namespace {
// What the lines give, once the game has counted them, and the amounts in what is said about it.
void GivePrizes(uint32_t system) {
    if (!g_changes || !g_changes->otherAmounts) return;
    const auto lines = [system](Picture picture) { return static_cast<int64_t>(Memory::Read32(system + kLinesOf + picture * 4)); };
    const int64_t cash = lines(kCash) * g_changes->cash + lines(kSevens) * g_changes->sevens;
    Memory::Write32(system + kGiven, static_cast<uint32_t>(std::min<int64_t>(cash, kMostCash)));
    Memory::Write32(system + kGivenStocks, static_cast<uint32_t>(std::min<int64_t>(lines(kStocks) * g_changes->stocks, 99)));
    for (uint32_t i = 0; i < kResultTextCount; ++i) {
        const uint32_t text = Memory::Read32(system + kResultTexts + i * 4);
        const int32_t amount = text == 0xD8D || text == 0xD8E ? g_changes->cash : text == 0xD90 ? g_changes->stocks : text == 0xD97 ? g_changes->sevens : -1;
        if (amount >= 0) Memory::Write32(system + kResultAmounts + i * 4, static_cast<uint32_t>(amount));
    }
}

// The amount in one of the texts before the game.
void ExplainAmount(uint32_t text, uint32_t amount) {
    if (!g_changes) return;
    if (text == 0xD7B || text == 0xD7C) Memory::Write32(amount, static_cast<uint32_t>(g_changes->cash));
    if (text == 0xD7E) Memory::Write32(amount, static_cast<uint32_t>(g_changes->stocks));
    if (text == 0xD83) Memory::Write32(amount, static_cast<uint32_t>(g_changes->sevens));
}
} // namespace

} // namespace FsMods::RoundTheBlocks

// Game::Slot::System::calcResult: counts the lines, and fills in what they give and what is said about them.
extern "C" void FS_ModSlotPrizes(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800EE4E4u);
    const uint32_t system = ctx->gpr[3];
    (*next)(ctx);
    FsMods::RoundTheBlocks::GivePrizes(system);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00EE4E4, FS_ModSlotPrizes, "FS_ModSlotPrizes");

// Game::MGSlot::mg_GetInformationText(int, int*, int*): what is said about the prizes before the game, and the amount in it.
extern "C" void FS_ModSlotExplains(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C9344u);
    const uint32_t amount = ctx->gpr[5];
    (*next)(ctx);
    FsMods::RoundTheBlocks::ExplainAmount(ctx->gpr[3], amount);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C9344, FS_ModSlotExplains, "FS_ModSlotExplains");
