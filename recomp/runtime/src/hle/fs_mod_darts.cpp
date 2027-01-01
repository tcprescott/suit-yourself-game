// The event arcade_setting for Dart of Gold: which prizes have how many of the first board's twelve fields, what they give,
// and the game's own words about both. Addresses are Fortune Street USA's (ST7E01 rev 0).
#include <algorithm>
#include <array>
#include <optional>
#include <string>

#include "abi_bridge.h"
#include "fs_mod_arcade_words.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsMods::DartOfGold {
namespace {
constexpr std::size_t kFields = 12;
// The prizes, by their numbers on the board. Whatever other prizes leave free has one coin.
enum Prize : uint32_t { kNothing, kCoin, kThreeCoins, kTreasure, kCard, kStocks, kShopValues, kBowser, kPrizeCount };
constexpr std::array<const char*, kPrizeCount> kFieldNames{nullptr, nullptr, "dart_of_gold_three_coins_fields", "dart_of_gold_treasure_fields",
    "dart_of_gold_cards_fields", "dart_of_gold_stocks_fields", "dart_of_gold_shop_values_fields", "dart_of_gold_bowser_fields"};
// What the game says about each prize before the throw, and after it: one text for a player, and the next for everyone.
constexpr std::array<uint32_t, kPrizeCount> kOffered{0, 0xDCA, 0xDCB, 0xDCC, 0xDCD, 0xDCE, 0xDCF, 0xDD0};
constexpr uint32_t kWonCoin = 0xDBBu;
// In Game::Darts::System
constexpr uint32_t kGivenCash = 0x3Cu, kGivenStocks = 0x40u, kResultText = 0x6Cu, kResultAmount = 0xECu;

struct Changes {
    std::array<int32_t, kPrizeCount> amounts;   // -1 for a prize without one
};
std::optional<Changes> g_changes;

int32_t AmountFor(uint32_t prize) { return prize < kPrizeCount ? g_changes->amounts[prize] : -1; }

// The fields of the first board are at `at`.
void ChangeBoard(uint32_t at) {
    g_changes.reset();
    PutMessagesBack();
    ArcadeSettings mods;
    if (!mods.on()) return;
    const bool easy = Memory::Read32(kEasyRules) != 0;
    const int32_t level = mods.level();
    std::array<uint32_t, kFields> fields{};
    for (std::size_t i = 0; i < kFields; ++i) fields[i] = Memory::Read32(at + static_cast<uint32_t>(i) * 4);

    Changes after{};
    after.amounts.fill(-1);
    after.amounts[kCoin] = mods.ask("dart_of_gold_coin", 10 * level, kMostCash);
    after.amounts[kThreeCoins] = mods.ask("dart_of_gold_three_coins", 30 * level, kMostCash);
    after.amounts[kTreasure] = mods.ask("dart_of_gold_treasure", 100 * level, kMostCash);
    after.amounts[kStocks] = easy ? 5 * level : mods.ask("dart_of_gold_stocks", 5 * level, 99);

    std::array<uint32_t, kFields> wanted{};
    std::size_t used = 0;
    bool others = false;
    for (uint32_t prize = kThreeCoins; prize < kPrizeCount; ++prize) {
        if (easy && prize == kStocks) continue;    // There are none in Easy Rules.
        const int32_t before = static_cast<int32_t>(std::count(fields.begin(), fields.end(), prize));
        const int32_t count = mods.ask(kFieldNames[prize], before, kFields - 1);
        others = others || count != before;
        for (int32_t i = 0; i < count && used < kFields; ++i) wanted[used++] = prize;
    }
    std::fill(wanted.begin() + static_cast<std::ptrdiff_t>(used), wanted.end(), static_cast<uint32_t>(kCoin));
    WriteLog();
    if (!mods.changed()) return;
    // The board needs two kinds of fields to find where one ends.
    if (others && wanted.front() != wanted.back()) {
        fields = wanted;
        for (std::size_t i = 0; i < kFields; ++i) Memory::Write32(at + static_cast<uint32_t>(i) * 4, fields[i]);
    }
    g_changes = after;
    for (uint32_t prize = kCoin; prize < kPrizeCount; ++prize) {
        const auto count = static_cast<int32_t>(std::count(fields.begin(), fields.end(), prize));
        if (count != 0) ShowPercent(kOffered[prize], (count * 100 + static_cast<int32_t>(kFields) / 2) / static_cast<int32_t>(kFields));
    }
}

// The amount in what is said about a prize before the throw.
void ExplainAmount(uint32_t text, uint32_t amount) {
    if (!g_changes) return;
    const auto prize = std::find(kOffered.begin() + 1, kOffered.end(), text);
    if (prize == kOffered.end()) return;
    if (const int32_t changed = AmountFor(static_cast<uint32_t>(prize - kOffered.begin())); changed >= 0) Memory::Write32(amount, static_cast<uint32_t>(changed));
}

// What the first dart won, and the text about it.
void GivePrizes(uint32_t system) {
    const uint32_t text = Memory::Read32(system + kResultText);
    if (!g_changes || text < kWonCoin) return;
    const uint32_t prize = (text - kWonCoin) / 2 + kCoin;    // in the order of the prizes
    const int32_t changed = AmountFor(prize);
    if (changed < 0) return;
    Memory::Write32(system + (prize == kStocks ? kGivenStocks : kGivenCash), static_cast<uint32_t>(changed));
    Memory::Write32(system + kResultAmount, static_cast<uint32_t>(changed));
}
} // namespace

} // namespace FsMods::DartOfGold

// Game::Darts::Core::GetRandomZugaraL(standing, variant, int fields[12]): what is on the first board.
extern "C" void FS_ModDartsBoard(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8013CCF4u);
    const uint32_t fields = ctx->gpr[5];
    (*next)(ctx);
    FsMods::DartOfGold::ChangeBoard(fields);
}
REGISTER_NATIVE_WRAPPER_AS(0xF013CCF4, FS_ModDartsBoard, "FS_ModDartsBoard");

// Game::Darts::System::GetInfoTextStep(int, int* amount)
extern "C" void FS_ModDartsExplains(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8013DD5Cu);
    const uint32_t amount = ctx->gpr[5];
    (*next)(ctx);
    FsMods::DartOfGold::ExplainAmount(ctx->gpr[3], amount);
}
REGISTER_NATIVE_WRAPPER_AS(0xF013DD5C, FS_ModDartsExplains, "FS_ModDartsExplains");

// Game::Darts::System::calcResult
extern "C" void FS_ModDartsPrizes(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8013E98Cu);
    const uint32_t system = ctx->gpr[3];
    (*next)(ctx);
    FsMods::DartOfGold::GivePrizes(system);
}
REGISTER_NATIVE_WRAPPER_AS(0xF013E98C, FS_ModDartsPrizes, "FS_ModDartsPrizes");
