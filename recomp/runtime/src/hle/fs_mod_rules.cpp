// Mods that change rules: starting cash, dice, prices, payments, winning, bankruptcy, arcade games, venture cards and menu screens.
// Where it can, a native here lets the game's own function run first and then asks the mods about its answer.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "abi_bridge.h"
#include "fs_game_menu.h"
#include "fs_match_log.h"
#include "fs_mod_cards.h"
#include "fs_mod_memory.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "fs_online_match.h"
#include "fs_saved_matches.h"
#include "fs_seats.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

using namespace FsMods;

namespace {
int32_t ReadAmount(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }

int PlayerInTurn() {
    const int32_t player = ReadAmount(kCurrentPlayer);
    return player >= 0 && player < static_cast<int32_t>(kPlayerCount) ? player : -1;
}

bool StillPlaying(int player) {
    const uint32_t at = PlayerAddress(player);
    return Memory::Read8(at + 0x470u) != 0 && ReadAmount(at + 0x464u) <= 0;
}
} // namespace

// Called from the wrapper of Game::GameProgress::RollDice (fs_match_log.cpp), because a function has only one.
int FsMods::Rolled(uint32_t progress, int wanted, int kind, int number) {
    // Only kind 0 is a roll that counts. Kind 1 is the die still spinning, asked for every frame, and 2 stops it.
    // A wanted number was rolled before, here or on another player's computer, and has been through the mods.
    auto* host = Listeners("dice");
    const int player = PlayerInTurn();
    if (!host || kind != 0 || wanted > 0 || player < 0 || number < 1) return number;
    // Some venture cards have the player roll for a prize: with the board's die if this is -1, or one with so many sides.
    const int32_t prize = ReadAmount(progress + 0x22814u);
    // 8 is the most the game itself ever rolls.
    int32_t after = host->number("dice", {scripting::Player{player}, std::string(prize == 0 ? "move" : "prize")}, number, 1, std::max(number, 8));
    WriteLog();
    if (prize == 0) {
        Memory::Write32(kBoard + 0x5734u, static_cast<uint32_t>(after));    // the last roll
    } else {
        // A card has no prize for more than its die has.
        after = std::min(after, std::max(number, prize > 0 ? prize : ReadAmount(kBoard + 0x5424u)));
    }
    return after;
}

// Gm::Player::Init(number, cash): a player at the start of a match, or in a saved one with the cash they had. Numbers
// from 4 are the game's own copies.
extern "C" void FS_StartCash(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80090BACu);
    const int player = PlayerAt(ctx->gpr[3]);
    const auto before = static_cast<int32_t>(ctx->gpr[5]);
    auto* host = FsModMemory::IsLoading() ? nullptr : Listeners("start_cash");
    if (host && player >= 0 && ctx->gpr[4] == static_cast<uint32_t>(player) && before > 0) {
        ctx->gpr[5] = static_cast<uint32_t>(host->number("start_cash", player, before, 0, std::max(before, 99999)));
        WriteLog();
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0090BAC, FS_StartCash, "FS_StartCash");

// Gm::Place::CalcGain(int) const: a shop's price at its value, or with that much more invested. The game keeps the
// result; computer players also ask it to plan ahead.
extern "C" void FS_ShopPrice(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008FC34u);
    const uint32_t place = ctx->gpr[3];
    (*next)(ctx);
    auto* host = Listeners("shop_price");
    if (!host) return;
    const int square = SquareAt(place);
    if (square < 0) return;
    const auto before = static_cast<int32_t>(ctx->gpr[3]);
    ctx->gpr[3] = static_cast<uint32_t>(host->number("shop_price", {scripting::Square{square}}, before, std::min(before, 1), std::max(before, 99999)));
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF008FC34, FS_ShopPrice, "FS_ShopPrice");

// Gm::Player::CalcWakemae(payment): the commission a player gets from someone else's payment.
extern "C" void FS_Commission(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80091870u);
    const int player = PlayerAt(ctx->gpr[3]);
    const auto payment = static_cast<int32_t>(ctx->gpr[4]);
    (*next)(ctx);
    auto* host = Listeners("commission");
    if (!host || player < 0 || payment <= 0 || !StillPlaying(player)) return;
    const uint32_t at = PlayerAddress(player) + 0x4C0u;
    const int32_t before = ReadAmount(at);
    Memory::Write32(at, static_cast<uint32_t>(host->number("commission", {scripting::Player{player}, static_cast<double>(payment)}, before, 0, kMostCash)));
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0091870, FS_Commission, "FS_Commission");

// Gm::Area::CalcHaitou(payment) const: what each player with stock in the district gets from a payment there.
extern "C" void FS_Dividend(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800924C0u);
    const int district = DistrictAt(ctx->gpr[3]);
    const auto payment = static_cast<int32_t>(ctx->gpr[4]);
    (*next)(ctx);
    auto* host = Listeners("dividend");
    if (!host || district < 0 || payment <= 0) return;
    for (int player = 0; player < static_cast<int>(kPlayerCount); ++player) {
        if (ReadAmount(DistrictAddress(district) + 0x14u + static_cast<uint32_t>(player) * 4) <= 0) continue;
        const uint32_t at = PlayerAddress(player) + 0x4BCu;
        const int32_t before = ReadAmount(at);
        Memory::Write32(at, static_cast<uint32_t>(host->number("dividend", {scripting::Player{player}, district + 1.0, static_cast<double>(payment)},
                                                               before, 0, kMostCash)));
    }
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00924C0, FS_Dividend, "FS_Dividend");

// Gm::Area::CalcMaxStock(cash, int) const: how much stock that cash buys at once. A mod can only lower it, because
// the player could not pay for more and the game shows two digits.
extern "C" void FS_StockLimit(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80092730u);
    const int district = DistrictAt(ctx->gpr[3]);
    (*next)(ctx);
    auto* host = Listeners("stock_limit");
    const int player = PlayerInTurn();
    const auto before = static_cast<int32_t>(ctx->gpr[3]);
    if (!host || district < 0 || player < 0 || before <= 0) return;
    ctx->gpr[3] = static_cast<uint32_t>(std::min(before, host->number("stock_limit", {scripting::Player{player}, district + 1.0}, before, 0, 999)));
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0092730, FS_StockLimit, "FS_StockLimit");

// Gm::Player::IsGoalMoney() const: does the player win on reaching the bank?
extern "C" void FS_CanWin(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80091A78u);
    const int player = PlayerAt(ctx->gpr[3]);
    (*next)(ctx);
    if (FsSeats::Conceded(player)) {
        ctx->gpr[3] = 0;
        return;
    }
    auto* host = Listeners("can_win");
    if (!host || player < 0) return;
    ctx->gpr[3] = host->flag("can_win", player, ctx->gpr[3] != 0);
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0091A78, FS_CanWin, "FS_CanWin");

// Gm::Board::CheckBankrupt(player): called when a player in debt has nothing left to sell. It also counts the
// bankruptcy for the owner of the shop, so the mods are asked before it runs.
extern "C" void FS_Bankrupt(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8008365Cu);
    auto* host = Listeners("goes_bankrupt");
    const uint32_t player = ctx->gpr[4];
    if (host && player < kPlayerCount && ReadAmount(PlayerAddress(static_cast<int>(player)) + 0x4B0u) < 0 && StillPlaying(static_cast<int>(player))) {
        const bool bankrupt = host->flag("goes_bankrupt", static_cast<int>(player), true);
        WriteLog();
        if (!bankrupt) {
            // The match can't go on while a player has less than nothing, so the rest of the debt is let go.
            const uint32_t at = PlayerAddress(static_cast<int>(player));
            Memory::Write32(at + 0x4B0u, static_cast<uint32_t>(ReadAmount(at + 0x4B0u) - ReadAmount(at + 0x408u)));
            Memory::Write32(at + 0x408u, 0);
            ctx->gpr[3] = 0;
            return;
        }
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF008365C, FS_Bankrupt, "FS_Bankrupt");

// Game::GameManager::procMiniGameResult(ST_MINIGAME_RESULT&): adds up what an arcade game gave. One result can be for
// several players, with a sum of cash for each, and the other prizes are the same for all of them.
extern "C" void FS_ArcadePrize(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800CF9D8u);
    const uint32_t result = ctx->gpr[4];
    OnlineMatch::ArcadeEnds(result);
    auto* host = Listeners("arcade_prize");
    const int turn = PlayerInTurn();
    if (host && turn >= 0) {
        uint32_t players = Memory::Read32(result + 0x18u);
        if (players == 0) players = 1u << turn;
        const bool each = Memory::Read8(result + 0x2Cu) != 0;
        int one = -1;
        for (int player = 0; player < static_cast<int>(kPlayerCount); ++player) {
            const uint32_t at = result + 0x1Cu + static_cast<uint32_t>(player) * 4;
            const bool wins = (players >> player & 1) != 0;
            const int32_t before = each ? ReadAmount(at) : wins ? ReadAmount(result) : 0;
            const int32_t after = wins ? host->number("arcade_prize", {scripting::Player{player}, std::string("cash")}, before,
                                                      -kMostCash, kMostCash) : before;
            Memory::Write32(at, static_cast<uint32_t>(after));
            if (wins && one < 0) one = player;
        }
        Memory::Write32(result + 0x18u, players);
        Memory::Write8(result + 0x2Cu, 1);
        struct Prize { const char* name; uint32_t offset; int32_t low, high; };
        for (const Prize& prize : {Prize{"stocks", 0x4, 0, 99}, Prize{"suit_yourself_cards", 0xC, 0, 9}, Prize{"shop_value_percent", 0x10, -90, 200}}) {
            if (one < 0) break;
            const int32_t before = ReadAmount(result + prize.offset);
            Memory::Write32(result + prize.offset, static_cast<uint32_t>(
                host->number("arcade_prize", {scripting::Player{one}, std::string(prize.name)}, before,
                             std::min(before, prize.low), std::max(before, prize.high))));
        }
        WriteLog();
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00CF9D8, FS_ArcadePrize, "FS_ArcadePrize");

// Gm::ChanceBoard::GetChanceNo(column, row) const: the venture card under a chosen panel, or -1 before anyone has
// chosen it. Everything that shows or runs a card asks this, many times. So the mods are asked once, and their
// card then lies under the panel.
extern "C" void FS_VentureCard(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009C40Cu);
    static uint64_t asked = 0;
    const uint32_t cards = ctx->gpr[3];
    const uint32_t panel = ctx->gpr[4] + ctx->gpr[5] * 8;
    (*next)(ctx);
    if (panel >= 64) return;
    const auto before = static_cast<int32_t>(ctx->gpr[3]);
    if (before < 0) {       // a new set of cards
        asked &= ~(1ull << panel);
        return;
    }
    auto* host = Listeners("venture_card");
    const int player = PlayerInTurn();
    if (!host || player < 0 || before < 1 || before > 128 || (asked >> panel & 1) != 0) return;
    asked |= 1ull << panel;
    int32_t after = host->number("venture_card", player, before, 1, 128);
    if (!FsModCards::Works(after)) after = before;
    WriteLog();
    Memory::Write16(cards + panel * 2, static_cast<uint16_t>(after));
    ctx->gpr[3] = static_cast<uint32_t>(after);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009C40C, FS_VentureCard, "FS_VentureCard");

// Gm::Board::DoChanceCard(card, ChanceArg&): what a venture card does. Mods can change what it does to the cash of
// the player who drew it, or give it such an effect.
extern "C" void FS_VentureCash(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800808B0u);
    const auto card = static_cast<int32_t>(ctx->gpr[4]);
    MatchLog::Step step("card", {{"card", card}});
    const int player = PlayerInTurn();
    const uint32_t cash = player < 0 ? 0 : PlayerAddress(player) + 0x408u;
    const int32_t start = player < 0 ? 0 : ReadAmount(cash);
    if (!FsModCards::Play(ctx, static_cast<uint32_t>(card), player)) (*next)(ctx);
    auto* host = Listeners("venture_cash");
    if (!host || player < 0) return;
    const int32_t before = ReadAmount(cash) - start;
    const int32_t after = host->number("venture_cash", {scripting::Player{player}, static_cast<double>(card)}, before, -kMostCash, kMostCash);
    MatchLog::ModChanged("venture_cash", player, before, after);
    WriteLog();
    // As a difference, because the mods may have moved cash meanwhile.
    if (after != before) FsModCards::AddCash(player, std::min(after - before, kMostCash - ReadAmount(cash)));
}
REGISTER_NATIVE_WRAPPER_AS(0xF00808B0, FS_VentureCash, "FS_VentureCash");

namespace {
// The menu screens that work without a connection, by number. "" is not for mods.
constexpr std::array<const char*, 58> kScreens{
    "", "title", "opening", "", "rule_select", "options", "", "free_play_board", "board_confirm", "match_settings",
    "", "", "top_menu", "data_select", "customize", "item_shop", "collection", "trophies", "records", "",
    "results", "", "history", "venture_cards", "character_analysis", "sound_test", "", "", "zone_select", "world_map"};

const std::vector<std::string>& ScreenNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> all;
        for (const char* name : kScreens)
            if (name && *name) all.emplace_back(name);
        return all;
    }();
    return names;
}
} // namespace

// Game::GameSequenceManager::ChangeScene(screen, bool): leaves a menu screen for another.
extern "C" void FS_OpenScreen(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E8D88u);
    SavedMatches::NextScene(ctx);
    if (auto* host = FsGameMenu::OpensOwnScreen() ? nullptr : Listeners("open_screen")) {
        const auto name = [](uint32_t screen) { return screen < kScreens.size() && kScreens[screen] ? std::string(kScreens[screen]) : std::string(); };
        const std::string before = name(ctx->gpr[4]);
        if (!before.empty()) {
            const std::string after = host->choice("open_screen", {name(Memory::Read32(ctx->gpr[3] + 0x2A8u))}, before, ScreenNames());
            WriteLog();
            for (uint32_t i = 0; after != before && i < kScreens.size(); ++i)
                if (name(i) == after) ctx->gpr[4] = i;
        }
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E8D88, FS_OpenScreen, "FS_OpenScreen");
