// Venture cards that mods made with game.card: their words on the screen, and their effect.
//
// Each of the game's cards has a state object (Game::ChanceCardCard makes it) that says what to show and when the card
// is done. A mod's card borrows the state of card 1, which ends as soon as it has been read, and brings its own words.
// The picture is still the one of the card's number, because the window loads it by itself.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_mod_cards.h"

#include <utility>

#include "abi_bridge.h"
#include "boardfile/check.h"
#include "fs_guest.h"
#include "fs_mod_memory.h"
#include "fs_mod_text.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsModCards {
namespace {
constexpr uint32_t kPlainCard = 1;          // no question, no sound, and then the turn ends
constexpr uint32_t kNumberText = 0x0C, kMessage = 0x438;    // in a card's state
constexpr uint32_t kDrawn = 0x44C;          // in a player: every card's effect starts by setting it to 0

uint32_t g_shown = 0;                       // the mod's card that was opened last, or 0 if that was one of the game's
bool g_cashMoved = false;                   // since the players' panels were last told
} // namespace

std::string Text(uint32_t card) {
    const auto* host = FsMods::RunningMods();
    const std::string* text = host && FsModMemory::Playing() ? host->cardText(static_cast<int>(card)) : nullptr;
    return text ? FsModText::Clean("", *text) : std::string();
}

bool Works(int card) {
    return Memory::Read32(FsMods::kEasyRules) == 0 || !boardfile::cardNeedsDistricts(card) || !Text(static_cast<uint32_t>(card)).empty();
}

bool Play(CpuContext* ctx, uint32_t card, int player) {
    if (g_shown == 0 || g_shown != card || player < 0) return false;
    FsMods::PutMessagesBack();
    Memory::Write32(FsMods::PlayerAddress(player) + kDrawn, 0);
    // The mod can be gone since the card was opened. Then it does nothing, rather than something else than it said.
    if (auto* host = FsMods::RunningMods()) host->playCard(static_cast<int>(card), player);
    FsMods::WriteLog();
    const FsGuest::Stack stack(ctx);
    FsGuest::Call(ctx, 0x8007E68Cu, {FsMods::kBoard});    // Gm::Board::RecalcAll, as after every card
    ctx->gpr[3] = 1;
    return true;
}

void ShowCash(CpuContext* ctx) {
    if (!std::exchange(g_cashMoved, false)) return;
    const uint32_t progress = Memory::Read32(0x80817708u);                  // Game::GameProgress::Get
    const uint32_t panels = progress ? Memory::Read32(progress + 0x348u) : 0;
    if (panels == 0) return;
    const CpuContext saved = *ctx;
    {
        const FsGuest::Stack stack(ctx);
        FsGuest::Call(ctx, 0x80122F14u, {panels});                          // Game::PlayerStatusUI::SyncValue
    }
    *ctx = saved;
}

void AddCash(int player, int32_t amount) {
    const uint32_t at = FsMods::PlayerAddress(player);
    // Net worth is cash, shops and stock added up.
    for (const uint32_t offset : {0x408u, 0x4B0u}) Memory::Write32(at + offset, Memory::Read32(at + offset) + static_cast<uint32_t>(amount));
    g_cashMoved = true;
}

// Game::ChanceCardCard::getChanceCardStateFactory(card)
extern "C" void FS_CardState(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8019FA04u);
    const uint32_t card = ctx->gpr[4];
    if (g_shown != 0) FsMods::PutMessagesBack();
    const std::string text = Text(card);
    g_shown = text.empty() ? 0 : card;
    if (text.empty()) return (*next)(ctx);
    ctx->gpr[4] = kPlainCard;
    (*next)(ctx);
    const uint32_t state = ctx->gpr[3];
    if (state == 0) return;
    const FsGuest::Stack stack(ctx);
    // The message window finds the words by their number.
    const uint32_t message = FsGuest::Call(ctx, 0x800F83C0u, {card});    // Game::uitext::get_card_message_id
    FsMods::SetMessageForNow(message, text);
    Memory::Write32(state + kMessage, message);
    FsGuest::WriteText(state + kNumberText, std::to_string(card));
    ctx->gpr[3] = state;
}
REGISTER_NATIVE_WRAPPER_AS(0xF019FA04, FS_CardState, "FS_CardState");

// Game::GameSequenceDataAdapter::SetChanceCardReleased(card, bool): puts a card in the player's collection. They haven't
// seen the game's card when a mod's stood in for it.
extern "C" void FS_CardCollected(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80210F60u);
    if (g_shown == 0 || !FsModMemory::InMatch()) (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0210F60, FS_CardCollected, "FS_CardCollected");
} // namespace FsModCards
