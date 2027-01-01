// Mods that change how computer players think. Each native here lets the game decide first and then asks the mods.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "abi_bridge.h"
#include "fs_mods_shared.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

using namespace FsMods;

namespace {
// Ai::g_ai_param: how each character plays, at each of eight stages of a match.
constexpr uint32_t kCpuHabits = 0x80453D00u;
constexpr uint32_t kHabitSize = 0xDCu;
constexpr uint32_t kStages = 8;
constexpr uint32_t kProfiles = 72;      // characters, then kinds of Mii, then three strong players

struct CpuHabit {
    const char* name;
    uint32_t standard, easy;            // where it is, by rules
    int32_t high;
};
constexpr std::array<CpuHabit, 6> kHabits{{
    {"stock_bought_at_once", 0xC6, 0xC6, 999},
    {"cash_before_investing", 0x86, 0x86, 32000},
    {"cash_kept_when_investing", 0x90, 0x92, 32000},
    {"most_invested_at_once", 0xC8, 0xCA, 9999},
    {"rebuild_chance", 0x80, 0x80, 100},
    {"trade_chance", 0xB4, 0xB4, 100},
}};

// The game copies a player's habits out of the table right after it has worked out the stage of the match. The
// table is shared by everyone with the same character, so it holds one player's changes only until the next asks.
struct ChangedHabits {
    uint32_t at = 0;
    std::array<uint16_t, kHabits.size()> before{};
} g_changedHabits;

void RestoreHabits(bool easy) {
    if (g_changedHabits.at == 0) return;
    for (std::size_t i = 0; i < kHabits.size(); ++i)
        Memory::Write16(g_changedHabits.at + (easy ? kHabits[i].easy : kHabits[i].standard), g_changedHabits.before[i]);
    g_changedHabits.at = 0;
}

constexpr uint32_t kAiPlayer = 0x0, kAiCharacter = 0x18, kAiPlaysLike = 0x1C;
constexpr uint32_t kAnswerDistrict = 0xC, kAnswerSquare = 0x10, kAnswerCount = 0x20, kAnswerAmount = 0x24, kAnswerNo = 0x2C;

int32_t ReadNumber(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }

// Changes a yes or no about the square the player stands on. The game has checked that the shop is for sale, but
// a mod must not make a player buy what they can't pay.
void AskAboutShop(CpuContext* ctx, const char* event, int player, uint32_t answer, int32_t times) {
    auto* host = Listeners(event);
    if (!host || player < 0) return;
    const int32_t square = ReadNumber(PlayerAddress(player) + 0x40Cu);
    if (square < 0 || square >= ReadNumber(kSquareCount)) return;
    const bool yes = ctx->gpr[3] == 0;
    const bool changed = host->flag(event, {scripting::Player{player}, scripting::Square{square}}, yes);
    WriteLog();
    if (changed == yes) return;
    const int64_t cost = static_cast<int64_t>(ReadNumber(SquareAddress(square) + 0x2Cu)) * times;
    const int64_t means = static_cast<int64_t>(ReadNumber(PlayerAddress(player) + 0x408u)) + ReadNumber(PlayerAddress(player) + 0x4B4u);
    if (changed && cost > means) return;
    ctx->gpr[3] = changed ? 0 : 1;
    Memory::Write32(answer + kAnswerNo, ctx->gpr[3]);
}
} // namespace

// Ai::Player::CalcGameStage(): works out how far the match is. The three callers look up the player's habits next.
extern "C" void FS_CpuStage(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009F6D4u);
    const uint32_t ai = ctx->gpr[3];
    (*next)(ctx);
    const bool easy = Memory::Read32(kEasyRules) != 0;
    RestoreHabits(easy);
    const int player = PlayerAt(Memory::Read32(ai + kAiPlayer));
    if (player < 0) return;
    const int32_t character = ReadNumber(ai + kAiCharacter);
    if (auto* host = Listeners("cpu_character")) {
        // Miis have no character of their own, so a mod is told "mii" and may choose one.
        static const std::vector<std::string> choices = [] {
            auto names = CharacterNames();
            names.emplace_back("mii");
            return names;
        }();
        const std::string before = character < 0 ? "mii" : CharacterName(character);
        if (!before.empty()) {
            const std::string after = host->choice("cpu_character", {scripting::Player{player}}, before, choices);
            Memory::Write32(ai + kAiPlaysLike, after == before ? 0xFFFFFFFFu : static_cast<uint32_t>(CharacterNumber(after)));
            WriteLog();
        }
    }
    auto* host = Listeners("cpu_habit");
    if (!host) return;
    int32_t profile = ReadNumber(ai + kAiPlaysLike);
    if (profile < 0) profile = character;
    if (profile < 0) {      // a Mii: two of its titles choose one of 30 kinds
        const int32_t one = ReadNumber(ai + 0x2700u), two = ReadNumber(ai + 0x2704u);
        if (one < 0 || two < 0) return;
        profile = 39 + Memory::Read8(0x80412E38u + Memory::Read8(0x80412D38u + static_cast<uint32_t>(one)) * 0x10u +
                                     Memory::Read8(0x80412D38u + static_cast<uint32_t>(two)));
    }
    const uint32_t stage = ctx->gpr[3];
    if (profile >= static_cast<int32_t>(kProfiles) || stage >= kStages) return;
    const uint32_t at = kCpuHabits + (static_cast<uint32_t>(profile) * kStages + stage) * kHabitSize;
    for (std::size_t i = 0; i < kHabits.size(); ++i) {
        const CpuHabit& habit = kHabits[i];
        const uint32_t address = at + (easy ? habit.easy : habit.standard);
        const uint16_t before = Memory::Read16(address);
        g_changedHabits.before[i] = before;
        const int32_t after = host->number("cpu_habit", {scripting::Player{player}, std::string(habit.name)}, before,
                                           0, std::max<int32_t>(before, habit.high));
        Memory::Write16(address, static_cast<uint16_t>(after));
    }
    g_changedHabits.at = at;
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF009F6D4, FS_CpuStage, "FS_CpuStage");

// Ai::Player::MmSellStock(Command&): sell stock of a district, so that the rival who holds most of it loses net worth? The
// game only looks at a rival who holds 99 or more. tools/patch_dol.py makes it read that number from here.
extern "C" void FS_CpuSellStock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800A3944u);
    constexpr uint32_t kNoticed = 0x8081EDDCu;
    int32_t noticed = 99;
    const int player = PlayerAt(Memory::Read32(ctx->gpr[3] + kAiPlayer));
    if (auto* host = Listeners("cpu_habit"); host && player >= 0) {
        noticed = host->number("cpu_habit", {scripting::Player{player}, std::string("rival_stock_noticed")}, noticed, 1, 999);
        WriteLog();
    }
    Memory::Write32(kNoticed, static_cast<uint32_t>(noticed));
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00A3944, FS_CpuSellStock, "FS_CpuSellStock");

// Ai::Player::AskBuyShop(Command&): buy the free shop I'm standing on?
extern "C" void FS_CpuBuyShop(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009F8B4u);
    const int player = PlayerAt(Memory::Read32(ctx->gpr[3] + kAiPlayer));
    const uint32_t answer = ctx->gpr[4];
    (*next)(ctx);
    AskAboutShop(ctx, "cpu_buy_shop", player, answer, 1);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009F8B4, FS_CpuBuyShop, "FS_CpuBuyShop");

// Ai::Player::AskBuyShop5(Command&): buy another player's shop, for five times its value?
extern "C" void FS_CpuBuyOut(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009F944u);
    const int player = PlayerAt(Memory::Read32(ctx->gpr[3] + kAiPlayer));
    const uint32_t answer = ctx->gpr[4];
    (*next)(ctx);
    AskAboutShop(ctx, "cpu_buy_out", player, answer, 5);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009F944, FS_CpuBuyOut, "FS_CpuBuyOut");

// Ai::Player::AskBuyStock(Command&, bool): which district, and how many? A mod can lower or raise the number, up to
// what the player's cash buys, and 0 buys nothing.
extern "C" void FS_CpuBuyStock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009FB44u);
    static const auto most = ::GuestFunctions::NextTranslation(0x80092730u);     // Gm::Area::CalcMaxStock
    const int player = PlayerAt(Memory::Read32(ctx->gpr[3] + kAiPlayer));
    const uint32_t answer = ctx->gpr[4];
    (*next)(ctx);
    auto* host = Listeners("cpu_buy_stock");
    if (!host || player < 0 || ctx->gpr[3] != 0) return;
    const int32_t district = ReadNumber(answer + kAnswerDistrict);
    if (district < 0 || district >= static_cast<int32_t>(kDistrictCount)) return;
    const int32_t before = ReadNumber(answer + kAnswerCount);
    int32_t after = host->number("cpu_buy_stock", {scripting::Player{player}, district + 1.0}, before, 0, 999);
    WriteLog();
    if (after == before) return;
    if (after > before) {
        const CpuContext saved = *ctx;
        ctx->gpr[3] = DistrictAddress(district);
        ctx->gpr[4] = Memory::Read32(PlayerAddress(player) + 0x408u);
        ctx->gpr[5] = 0;
        (*most)(ctx);
        after = std::min(after, std::max(before, static_cast<int32_t>(ctx->gpr[3])));
        *ctx = saved;
    }
    Memory::Write32(answer + kAnswerCount, static_cast<uint32_t>(after));
    if (after != 0) return;
    Memory::Write32(answer + kAnswerDistrict, 0xFFFFFFFFu);
    Memory::Write32(answer + kAnswerNo, 1);
    ctx->gpr[3] = 1;
}
REGISTER_NATIVE_WRAPPER_AS(0xF009FB44, FS_CpuBuyStock, "FS_CpuBuyStock");

// Ai::Player::AskZoushi(Command&, kind, bool): which shop, and how much? The kind is 0 for a normal investment;
// venture cards have others with their own rules, which are left alone.
extern "C" void FS_CpuInvest(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800A2400u);
    const int player = PlayerAt(Memory::Read32(ctx->gpr[3] + kAiPlayer));
    const uint32_t answer = ctx->gpr[4];
    const bool normal = ctx->gpr[5] == 0;
    (*next)(ctx);
    auto* host = Listeners("cpu_invest");
    if (!host || player < 0 || !normal || ctx->gpr[3] != 0) return;
    const int32_t square = ReadNumber(answer + kAnswerSquare);
    if (square < 0 || square >= ReadNumber(kSquareCount)) return;
    const int32_t before = ReadNumber(answer + kAnswerAmount);
    int32_t after = host->number("cpu_invest", {scripting::Player{player}, scripting::Square{square}}, before, 0, 999);
    WriteLog();
    if (after == before) return;
    const int32_t room = ReadNumber(SquareAddress(square) + 0x44u) - ReadNumber(SquareAddress(square) + 0x2Cu);
    const int32_t means = ReadNumber(PlayerAddress(player) + 0x408u);
    if (after > before) after = std::max(before, std::min({after, room, means}));
    Memory::Write32(answer + kAnswerAmount, static_cast<uint32_t>(after));
    if (after != 0) return;
    Memory::Write32(answer + kAnswerSquare, 0xFFFFFFFFu);
    Memory::Write32(answer + kAnswerNo, 1);
    ctx->gpr[3] = 1;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00A2400, FS_CpuInvest, "FS_CpuInvest");
