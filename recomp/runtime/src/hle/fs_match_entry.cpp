#include "fs_match_entry.h"

#include <cstddef>
#include <iterator>

#include "fs_guest.h"
#include "fs_online_match.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsMatchEntry {
namespace {
constexpr uint32_t kVolatileFlags = 0x8081727Cu, kMatchSettings = 0x214u;
constexpr uint32_t kMatchSequence = 2;    // Sequence::SEQUENCE
// The board and the rules, and a byte that Free Play sets.
constexpr uint32_t kSetup[] = {0x214, 0x215, 0x216, 0x217, 0x218, 0x219, 0x21A, 0x21B, 0x226, 0x227, 0x229, 0x22A, 0x22B, 0x22C, 0x232}, kFreePlay = 0x228;
// For each of the four players.
constexpr uint32_t kSeats = 4, kSeatSize = 0x84, kCpu = 0x54, kCpuHere = 0x58, kRemote = 0x5C, kPort = 0x60, kColor = 0x6C, kPlace = 0x70;

bool g_requested = false;

} // namespace

uint32_t Settings() {
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    return flags == 0 ? 0 : flags + kMatchSettings;
}

void Fill(CpuContext* ctx, const std::array<Seat, 4>& seats) {
    const uint32_t settings = Settings();
    if (settings == 0) return;
    std::array<uint32_t, 8> arguments;    // of the function that this may come before
    for (std::size_t i = 0; i < arguments.size(); ++i) arguments[i] = ctx->gpr[3 + i];
    std::array<uint8_t, std::size(kSetup)> chosen;
    for (std::size_t i = 0; i < chosen.size(); ++i) chosen[i] = Memory::Read8(settings + kSetup[i]);
    const FsGuest::Stack stack(ctx);
    FsGuest::Call(ctx, 0x801C8380u, {settings});    // Game::GAMESELECT_INFO::Init
    for (std::size_t i = 0; i < chosen.size(); ++i) Memory::Write8(settings + kSetup[i], chosen[i]);
    Memory::Write8(settings + kFreePlay, 1);
    for (uint32_t i = 0; i < seats.size(); ++i)
        if (seats[i].used) FsGuest::Call(ctx, 0x801C6ECCu, {settings + kSeats + i * kSeatSize, seats[i].character});    // Game::_PLAYERINFO::CreatePlayer
    FsGuest::Call(ctx, 0x801C8428u, {settings});    // DecidePlayerColor
    for (uint32_t i = 0; i < seats.size(); ++i) {
        const uint32_t seat = settings + kSeats + i * kSeatSize;
        Memory::Write32(seat + kPlace, i);
        if (!seats[i].used) continue;
        Memory::Write32(seat + kColor, seats[i].color);
        Memory::Write32(seat + kCpu, !seats[i].person);
        Memory::Write32(seat + kCpuHere, !seats[i].person);
        Memory::Write32(seat + kRemote, 0);
        Memory::Write32(seat + kPort, seats[i].person ? 0 : 0xFFFFFFFFu);
    }
    FsGuest::Call(ctx, 0x801C8B50u, {settings});    // DecideOtegaruColor
    for (std::size_t i = 0; i < arguments.size(); ++i) ctx->gpr[3 + i] = arguments[i];
}

void Request() { g_requested = true; }
void Cancel() { g_requested = false; }

static void InScene(CpuContext* ctx, uint32_t scene) {
    if (!g_requested || Settings() == 0) return;
    g_requested = false;
    const FsGuest::Stack stack(ctx);
    FsGuest::Call(ctx, 0x80167AECu, {scene, kMatchSequence});    // Game::GameSceneBase::ChangeSequence
}

} // namespace FsMatchEntry

// Game::GameSceneBase::exec(): one frame of a screen of the menus.
extern "C" void FS_SceneFrame(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80166B04u);
    const uint32_t scene = ctx->gpr[3];
    (*next)(ctx);
    OnlineMatch::InScene(scene);
    FsMatchEntry::InScene(ctx, scene);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0166B04, FS_SceneFrame, "FS_SceneFrame");
