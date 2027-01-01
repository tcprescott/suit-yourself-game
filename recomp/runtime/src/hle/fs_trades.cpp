// A limit on how often a player can offer the same player a trade in one turn. Off unless somebody sets one, as in the original.
//
// Buying a shop, selling one and swapping shops all end in a menu that asks the player who offers whether to go
// ahead: Game::GPProcShopSell::ProcSellBuyOwn for the first two, Game::GPProcShopExchange::ProcNegotiateOwn for the
// last. "Yes" moves the deal on to the other player, and that is what counts as an offer; the other player's own
// proposal in return does not. Once the limit is reached, that menu says so and can only be left. The menu never
// answers "yes" then, whoever or whatever made the choice, so a decision from another machine can't get past it.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_trades.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <utility>

#include <toml.hpp>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_match_log.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_config.h"

namespace FsTrades {
namespace {
constexpr const char* kSection = "trades";
constexpr const char* kKey = "offers_per_turn";
constexpr int kDefault = 0, kNotSet = -1, kSeats = 4;
constexpr uint32_t kProgress = 0x80817708u, kCurrent = 0x408;    // Game::GameProgress
constexpr uint32_t kTurns = 0x404;                               // Gm::Player

std::atomic<int> g_own{kNotSet}, g_forMatch{kNotSet};

struct Offers {
    int32_t turn = -1;    // of the player who offers
    int count = 0;
};
std::array<std::array<Offers, kSeats>, kSeats> g_offers;    // [from][to]
int g_refusedTo = -1;       // while the game asks about an offer that is one too many
int32_t g_onlyRow = -1;     // the menu window has only its last row, which answers this

int Load() {
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        return std::clamp(toml::find_or(file, kSection, kKey, kDefault), 0, kMost);
    } catch (const std::exception&) {
        return kDefault;
    }
}

bool IsSeat(int seat) { return seat >= 0 && seat < kSeats; }

Offers& Made(int from, int to) {
    Offers& offers = g_offers[static_cast<size_t>(from)][static_cast<size_t>(to)];
    const auto turn = static_cast<int32_t>(Memory::Read32(FsGuest::kPlayers + static_cast<uint32_t>(from) * FsGuest::kPlayerSize + kTurns));
    if (offers.turn != turn) offers = {turn, 0};
    return offers;
}

struct Words {
    const char* language;
    const char* before;
    const char* after;
};
constexpr std::array<Words, 5> kWords = {{
    {"en", "You can't make ", " any more offers this turn. You can make another on your next turn."},
    {"fr", "Tu ne peux plus faire d'offre à ", " pendant ce tour. Tu pourras réessayer au prochain."},
    {"es", "Ya no puedes hacer más ofertas a ", " en este turno. Podrás hacer otra en el próximo."},
    {"de", "Du kannst ", " in diesem Zug kein Angebot mehr machen. Im nächsten Zug geht es wieder."},
    {"it", "Non puoi fare altre offerte a ", " in questo turno. Potrai farne un'altra nel prossimo."},
}};

// Runs one of the two procs. `target` is where it keeps the other player, `stage` turns from 0 to 1 with the offer.
template <typename Function>
void AskAboutOffer(CpuContext* ctx, Function next, uint32_t target, uint32_t stage) {
    const uint32_t proc = ctx->gpr[3];
    const int from = static_cast<int32_t>(Memory::Read32(Memory::Read32(kProgress) + kCurrent));
    const int to = static_cast<int32_t>(Memory::Read32(proc + target));
    const uint32_t before = Memory::Read32(proc + stage);
    g_refusedTo = MayOffer(from, to) ? -1 : to;
    (*next)(ctx);
    g_refusedTo = -1;
    if (before == 0 && Memory::Read32(proc + stage) == 1 && IsSeat(from) && IsSeat(to)) ++Made(from, to).count;
}
} // namespace

int Limit() {
    if (const int shared = g_forMatch; shared != kNotSet) return shared;
    if (g_own == kNotSet) g_own = Load();
    return g_own;
}

void Set(int limit) {
    g_own = std::clamp(limit, 0, kMost);
    RuntimeConfigFile::WriteSetting(kSection, kKey, std::to_string(g_own));
}

void SetForMatch(int limit) { g_forMatch = std::clamp(limit, 0, kMost); }
void ClearForMatch() { g_forMatch = kNotSet; }
bool IsSetForMatch() { return g_forMatch != kNotSet; }

bool MayOffer(int from, int to) {
    const int limit = Limit();
    return limit == 0 || !IsSeat(from) || !IsSeat(to) || Made(from, to).count < limit;
}

void MatchStarting() {
    g_offers = {};
    g_refusedTo = g_onlyRow = -1;
}

std::string Refusal() {
    if (g_refusedTo < 0) return "";
    const std::string language = FsGuest::Language();
    const auto found = std::find_if(kWords.begin(), kWords.end(), [&](const Words& words) { return language == words.language; });
    const Words& words = found == kWords.end() ? kWords[0] : *found;
    return words.before + MatchLog::PlayerName(g_refusedTo) + words.after;
}

bool OnlyRow(uint32_t& look) {
    // The menu that asks has three rows for a sale and four for a swap; the window's other uses here have none or two.
    const uint32_t rows = look & 0xFFF;
    const bool only = g_refusedTo >= 0 && rows >= 3;
    g_onlyRow = only ? static_cast<int32_t>(rows) - 1 : -1;
    if (only) look = (look & ~0xFFFu) | 1;
    return only;
}

bool KeepRow(int32_t answer, uint32_t& row) {
    if (g_refusedTo < 0 || g_onlyRow < 0) return true;
    row = 0;
    return answer == g_onlyRow;
}

// Game::GPProcShopSell::ProcSellBuyOwn(GameProgress*, GameInputBase*)
extern "C" void FS_AskToTrade(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80142C98u);
    AskAboutOffer(ctx, next, 0x4C, 0x58);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0142C98, FS_AskToTrade, "FS_AskToTrade");

// Game::GPProcShopExchange::ProcNegotiateOwn(GameProgress*, GameInputBase*)
extern "C" void FS_AskToSwap(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801341E0u);
    AskAboutOffer(ctx, next, 0x68, 0x78);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01341E0, FS_AskToSwap, "FS_AskToSwap");

// Game::MenuWindowUI::GetResult() const: -2 while the menu is open
extern "C" void FS_MenuResult(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801ECA58u);
    (*next)(ctx);
    if (g_refusedTo >= 0 && g_onlyRow >= 0 && static_cast<int32_t>(ctx->gpr[3]) != -2) ctx->gpr[3] = static_cast<uint32_t>(g_onlyRow);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01ECA58, FS_MenuResult, "FS_MenuResult");

} // namespace FsTrades
