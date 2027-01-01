// What mods keep for a match. See fs_mod_memory.h.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_mod_memory.h"

#include <utility>

#include "abi_bridge.h"
#include "fs_audience.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "fs_online_match.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsModMemory {
namespace {
constexpr uint32_t kRandom = 0x80814D68u;       // Gm::Random: four words
constexpr uint32_t kTurnCount = FsMods::kBoard + 0x53FCu;

bool g_inMatch = false, g_playing = false, g_loading = false;
Kept g_kept;

void WriteTo(uint32_t saved) {
    g_kept.WriteTo([&](uint32_t at, uint32_t word) { Memory::Write32(saved + at, word); });
    if (OnlineMatch::Playing()) Memory::Write32(saved + At(kSwitchedOff), FsMods::RunningMods()->switchedOff());
}
} // namespace

void MatchStarting() {
    g_inMatch = true;
    g_playing = false;
    g_kept = {Memory::Read32(kRandom) ^ Memory::Read32(kRandom + 4), 0, {}};
}

void MatchEnding() {
    g_inMatch = g_playing = false;
    g_kept.numbers.clear();
}

bool InMatch() { return g_inMatch; }
bool Playing() { return g_playing; }

std::optional<int32_t> Recall(uint32_t key) { return g_kept.Recall(key); }
bool Remember(uint32_t key, std::optional<int32_t> value) { return g_kept.Remember(key, value); }

uint64_t Chance() { return uint64_t{g_kept.seed} << 32 | (g_playing ? Memory::Read32(kTurnCount) + 1 : 0); }

void TurnBegins() {
    if (!g_inMatch) return;
    g_playing = true;
    // A quick save is made in a turn that has begun already, and it begins again when the match goes on.
    const int32_t turn = static_cast<int32_t>(Memory::Read32(kTurnCount)) + 1;
    if (turn == g_kept.told) return;
    g_kept.told = turn;
    FsAudience::TurnBegins(turn);
    auto* host = FsMods::Listeners("turn_begins");
    const uint32_t player = Memory::Read32(FsMods::kCurrentPlayer);
    if (!host || player >= FsMods::kPlayerCount) return;
    host->tell("turn_begins", {scripting::Player{static_cast<int>(player)}}, turn);
    FsMods::WriteLog();
}

void Loading() { g_loading = true; }
bool IsLoading() { return g_loading; }

void Loaded(uint32_t saved) {
    g_loading = false;
    if (saved == 0) return;
    g_playing = g_inMatch;
    auto kept = Kept::ReadFrom([&](uint32_t at) { return Memory::Read32(saved + at); });
    if (!kept) {    // from a match without mods
        g_kept.told = 0;
        g_kept.numbers.clear();
        return;
    }
    g_kept = std::move(*kept);
    // Every PC has the same mods in an online match. One that failed only here, on a board that was out of step or because
    // this PC was slow, has to go on, or the match would be out of step again at once.
    if (auto* host = FsMods::RunningMods(); host && OnlineMatch::Playing()) {
        host->switchOff(Memory::Read32(saved + At(kSwitchedOff)));
        FsMods::WriteLog();
    }
}

bool HasNumbers(const std::vector<uint8_t>& state) {
    const std::size_t at = At(0);
    return state.size() >= at + 4 && state[at] == 'M' && state[at + 1] == 'O' && state[at + 2] == 'D' && state[at + 3] == 'S';
}
} // namespace FsModMemory

// Gm::Board::SaveGame(bytes, size): a quick save, and the match as it is before each turn. Returns how many bytes.
extern "C" void FS_SaveGame(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800837D0u);
    const uint32_t board = ctx->gpr[3], saved = ctx->gpr[4];
    (*next)(ctx);
    const auto size = static_cast<int32_t>(ctx->gpr[3]);
    const auto& parts = FsModMemory::kParts;
    if (board != FsMods::kBoard || saved == 0 || size < static_cast<int32_t>(parts.first + parts.apart * parts.count)) return;
    if (FsMods::AnyScripts() && FsModMemory::InMatch()) FsModMemory::WriteTo(saved);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00837D0, FS_SaveGame, "FS_SaveGame");
