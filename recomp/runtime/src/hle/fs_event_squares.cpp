// Event squares: stopping on one plays a venture card that the board's author chose.
//
// The square type exists in the original game (0x2E) but does nothing there, and none of the original boards has
// one, so nothing here changes them. Community boards use it: the card's number, 1 to 128, is in the byte that
// holds a shop's district. CSMM (Custom Street Map Manager, https://github.com/FortuneStreetModding/csmm-qt,
// GPL-3.0) gave the type this meaning. What it does here follows its "eventSquare" change; the code is our own.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "abi_bridge.h"
#include "boardfile/event_cards.h"
#include "fs_board_rules.h"
#include "fs_event_art.h"
#include "fs_event_squares.h"
#include "fs_guest.h"
#include "fs_map_icons.h"
#include "fs_mod_cards.h"
#include "fs_mods.h"
#include "guest_function_imports.h"
#include "memory.h"

extern "C" void GxNotifyGuestRamDmaWrite(uint32_t address, uint32_t size);

namespace FsEventSquares {
namespace {
constexpr uint8_t kVenture = 0x02, kBoon = 0x0C, kEvent = 0x2E;    // square types
constexpr uint32_t kCards = 128;

using namespace FsGuest;

bool IsEvent(uint32_t place) { return place != 0 && Memory::Read8(place + kPlaceType) == kEvent; }

// The square's card, or 0 if the board's number is not a card.
uint32_t CardOf(uint32_t place) {
    const uint32_t card = Memory::Read8(place + kPlaceParam);
    return card <= kCards ? card : 0;
}

// ---- stopping on one ----

uint32_t g_stopping = 0;    // the GPProcMoveStop that is running
uint32_t g_card = 0;        // the card to play

constexpr uint32_t kChangeMode = 0x800C08E8;                       // Game::GameProgress::changeMode
constexpr uint32_t kNextTurn = 0x0A, kCardStep = 0x1F, kCardRuns = 0x1C;    // Game::EN_PROGRESS_MODE

// Gives the card to the venture card window, as picking it from the grid would, and starts its effect.
void StartCard(CpuContext* ctx, uint32_t progress, uint32_t card) {
    const Stack stack(ctx, 0x20);
    const uint32_t manager = Call(ctx, 0x800CC634, {});            // Game::GameManager::Get
    const uint32_t dice = Memory::Read32(progress + 0x418);
    for (const uint32_t field : {0x22774u, 0x22778u, 0x22780u, 0x22784u, 0x2278Cu, 0x22790u})
        Memory::Write32(progress + field, 0);
    Memory::Write32(progress + 0x22788, dice);
    const std::array<uint32_t, 8> start = {0, 0, Memory::Read32(progress + 0x2277C), 0, 0, dice, 0, 0};
    for (uint32_t i = 0; i < start.size(); ++i) Memory::Write32(stack.at(i * 4), start[i]);

    const uint32_t window = Memory::Read32(progress + 0x308);      // Game::ChanceCardUI
    const uint32_t grid = Memory::Read32(window + 0x34), shown = Memory::Read32(window + 0x38);
    Memory::Write32(grid + 0x158, card);
    const uint32_t effect = Call(ctx, 0x8019FA04, {shown, card});  // ChanceCardCard::getChanceCardStateFactory
    Memory::Write32(shown + 0x54, effect);
    const uint32_t run = Memory::Read32(Memory::Read32(effect) + 0x1C);
    Call(ctx, run, {effect, manager, progress, Memory::Read32(progress + 0x408), stack.at(0), 0});
    Call(ctx, kChangeMode, {progress, kCardRuns, ~0u, ~0u, 0});
}

// ---- how one looks ----

uint32_t g_picture = 0;    // the picture ResFile::GetResTex answers with, while a square is given its picture

// Our picture for a card, for the top of the square. Cards of one kind share it, and it is kept until the game closes.
// 0 if there is no memory for it.
uint32_t PictureOf(CpuContext* ctx, uint32_t card) {
    static std::map<std::pair<boardfile::EventKind, bool>, uint32_t> made;
    const boardfile::EventCard about = boardfile::eventCard(static_cast<int>(card));
    const auto [entry, first] = made.try_emplace({about.kind, about.costs}, 0);
    if (!first) return entry->second;
    const std::vector<uint8_t> picture = FsEventArt::Texture(about);
    const uint32_t memory = New(ctx, static_cast<uint32_t>(picture.size()) + 32);
    if (memory == 0) return 0;
    const uint32_t at = (memory + 31) & ~31u;    // textures lie on 32 bytes
    for (size_t i = 0; i < picture.size(); ++i) Memory::Write8(at + static_cast<uint32_t>(i), picture[i]);
    GxNotifyGuestRamDmaWrite(at, static_cast<uint32_t>(picture.size()));
    return entry->second = at;
}

// Swaps the boon square's picture, on the tile's own copy of the model, for ours.
void ShowPicture(CpuContext* ctx, uint32_t tile) {
    const uint32_t place = Memory::Read32(tile + 0x74), model = Memory::Read32(tile + 0x34);
    if (model == 0) return;
    const uint32_t picture = PictureOf(ctx, CardOf(place));
    if (picture == 0) return;
    const Stack stack(ctx, 8);
    constexpr uint32_t boonPicture = 0x80411B40;    // "obj_mass_lucky01"
    Memory::Write32(stack.at(0), Memory::Read32(tile + 0x2C));     // the board's art, a shared_ptr
    Memory::Write32(stack.at(4), Memory::Read32(tile + 0x30));
    g_picture = picture;
    Call(ctx, 0x80053004, {model, boonPicture, stack.at(0), boonPicture});    // Model::Obj::ChangeTextureCopy
    g_picture = 0;
}

// The square's window has a drawing for each type but this one, which borrows the venture square's. Each type has
// two names, one for each look of the game's boards.
void GiveWindowDrawing() {
    constexpr uint32_t names = 0x80415DD0;
    for (uint32_t look = 0; look < 8; look += 4)
        Memory::Write32(names + kEvent * 8 + look, Memory::Read32(names + kVenture * 8 + look));
}

// ---- words ----

// The words are CSMM's.
const char* Name() {
    static const std::map<std::string, const char*> names = {
        {"jp", "イベントマス"}, {"en", "Event square"}, {"de", "Ereignisfeld"}, {"fr", "Case Action"},
        {"es", "Casilla del Acontecimiento"}, {"it", "Casella Avvenimento"}};
    return names.at(Language());
}
} // namespace

void PlayCard(uint32_t card) { g_card = card <= kCards ? card : 0; }

// Game::GPProcMoveStop::ProcStop(GameProgress*): what happens on the square where a player stops.
extern "C" void FS_ProcStop(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F9BF8u);
    g_stopping = ctx->gpr[3];
    g_card = 0;
    FsBoardRules::BeforeStop(g_stopping);
    (*next)(ctx);
    FsBoardRules::AfterStop();
    g_stopping = 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F9BF8, FS_ProcStop, "FS_ProcStop");

extern "C" void FS_ChangeMode(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(kChangeMode);
    // ProcStop ends the turn on squares that do nothing. It also does so, with +0x5E set, when the player could not
    // stop at all, and then the square's card is not played.
    if (g_stopping != 0 && ctx->gpr[4] == kNextTurn && Memory::Read8(g_stopping + 0x5E) == 0) {
        const uint32_t progress = ctx->gpr[3];
        const uint32_t character = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
        const uint32_t place = Memory::Read32(Memory::Read32(character + 0x188) + 0x74);
        if (IsEvent(place) && CardOf(place) != 0) {
            const uint32_t player = Memory::Read32(progress + 0x408), square = (place - kPlaces) / kPlaceSize;
            g_card = static_cast<uint32_t>(FsMods::Land(static_cast<int>(player), static_cast<int>(square), static_cast<int>(CardOf(place))));
            if (g_card != 0) ctx->gpr[4] = kCardStep;
        }
    }
    FsBoardRules::ChangeMode(ctx);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C08E8, FS_ChangeMode, "FS_ChangeMode");

// Game::GPProcChanceCard::Proc(GameProgress*, GameInputBase*): each step of a venture card.
extern "C" void FS_ChanceCardProc(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801B7B90u);
    const uint32_t progress = ctx->gpr[4];
    if (g_card != 0 && Memory::Read32(progress + 0x38) == kCardStep) {
        const uint32_t card = g_card;
        g_card = 0;
        StartCard(ctx, progress, card);
        return;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01B7B90, FS_ChanceCardProc, "FS_ChanceCardProc");

// Game::GameTile's constructor(Task::Base*, GameManager*, int, Gm::Place&, bool) picks a model by the square's type.
// An event square gets the boon square's, with our picture on it.
extern "C" void FS_GameTile(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80086B0Cu);
    const uint32_t place = ctx->gpr[7];
    if (!IsEvent(place)) return (*next)(ctx);
    GiveWindowDrawing();
    Memory::Write8(place + kPlaceType, kBoon);
    (*next)(ctx);
    Memory::Write8(place + kPlaceType, kEvent);
    const uint32_t tile = ctx->gpr[3];
    ShowPicture(ctx, tile);
    ctx->gpr[3] = tile;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0086B0C, FS_GameTile, "FS_GameTile");

// Game::GameTile::RefreshPlaceEX(bool, bool, bool, bool): the square changed, for example by a switch.
extern "C" void FS_RefreshPlace(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80087E18u);
    const uint32_t tile = ctx->gpr[3];
    (*next)(ctx);
    if (IsEvent(Memory::Read32(tile + 0x74))) ShowPicture(ctx, tile);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0087E18, FS_RefreshPlace, "FS_RefreshPlace");

// nw4r::g3d::ResFile::GetResTex(const char*) const: finds a picture by name.
extern "C" void FS_GetResTex(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80342DB0u);
    if (g_picture != 0) ctx->gpr[3] = g_picture;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0342DB0, FS_GetResTex, "FS_GetResTex");

// Game::MiniMapMap::Refresh(): the small map doesn't know the type either, so it passes as a venture square there until
// FsMapIcons gives it its own icon.
extern "C" void FS_MiniMapRefresh(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800B06B0u);
    const uint32_t map = ctx->gpr[3];
    std::vector<uint32_t> events;
    for (uint32_t i = 0; i < kPlaceCount; ++i)
        if (const uint32_t place = kPlaces + i * kPlaceSize; IsEvent(place)) events.push_back(place);
    for (const uint32_t place : events) Memory::Write8(place + kPlaceType, kVenture);
    (*next)(ctx);
    for (const uint32_t place : events) Memory::Write8(place + kPlaceType, kEvent);
    FsMapIcons::ChooseIcons(map);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00B06B0, FS_MiniMapRefresh, "FS_MiniMapRefresh");

// Game::uitext::get_place_name(Gm::PLACE_TYPE, int)
extern "C" void FS_PlaceName(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F8A58u);
    if (ctx->gpr[4] == kEvent) MakeString(ctx, ctx->gpr[3], Name());
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F8A58, FS_PlaceName, "FS_PlaceName");

// Game::uitext::get_place_string(Gm::PLACE_TYPE, int, bool): what a square does, in words. Here, the card's text.
extern "C" void FS_PlaceText(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F8B70u);
    const uint32_t out = ctx->gpr[3], index = ctx->gpr[5];
    if (ctx->gpr[4] != kEvent || index >= kPlaceCount) return (*next)(ctx);
    if (const uint32_t card = CardOf(kPlaces + index * kPlaceSize)) {
        const std::string own = FsModCards::Text(card);
        if (!own.empty()) return MakeString(ctx, out, own);
        const Stack stack(ctx);
        Call(ctx, 0x800F8328, {out, card});    // get_card_message
    } else {
        MakeString(ctx, out, "");
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F8B70, FS_PlaceText, "FS_PlaceText");
} // namespace FsEventSquares
