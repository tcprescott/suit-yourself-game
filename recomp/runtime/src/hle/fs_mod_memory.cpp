// What mods keep for a match. See fs_mod_memory.h.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_mod_memory.h"

#include <map>

#include "abi_bridge.h"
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
constexpr uint32_t kMagic = 0x4D4F4453u;        // "MODS", the seed, the last turn that mods were told of, and then pairs of a key and its number
constexpr uint32_t kFirstPair = 3;
constexpr uint32_t kWords = static_cast<uint32_t>(kParts.size * kParts.count / 4);
static_assert((kWords - kFirstPair) / 2 == kMostNumbers);
constexpr uint32_t kSwitchedOff = kWords - 1;   // the word that the pairs leave: in online matches, the mods that are off
static_assert(kFirstPair + kMostNumbers * 2 <= kSwitchedOff);

bool g_inMatch = false, g_playing = false, g_loading = false;
uint32_t g_seed = 0;
int32_t g_told = 0;                             // the last turn that has begun, from 1
std::map<uint32_t, int32_t> g_numbers;          // in order, so that every PC writes the same bytes

// Where a word of ours is in the bytes of a saved match.
constexpr uint32_t At(uint32_t word) {
    const uint32_t each = static_cast<uint32_t>(kParts.size / 4);
    return static_cast<uint32_t>(kParts.first + word / each * kParts.apart) + word % each * 4;
}

void WriteTo(uint32_t saved) {
    Memory::Write32(saved + At(0), kMagic);
    Memory::Write32(saved + At(1), g_seed);
    Memory::Write32(saved + At(2), static_cast<uint32_t>(g_told));
    uint32_t word = kFirstPair;
    for (const auto& [key, value] : g_numbers) {
        Memory::Write32(saved + At(word++), key);
        Memory::Write32(saved + At(word++), static_cast<uint32_t>(value));
    }
    while (word < kWords) Memory::Write32(saved + At(word++), 0);
    if (OnlineMatch::Playing()) Memory::Write32(saved + At(kSwitchedOff), FsMods::RunningMods()->switchedOff());
}
} // namespace

void MatchStarting() {
    g_inMatch = true;
    g_playing = false;
    g_told = 0;
    g_numbers.clear();
    g_seed = Memory::Read32(kRandom) ^ Memory::Read32(kRandom + 4);
}

void MatchEnding() {
    g_inMatch = g_playing = false;
    g_numbers.clear();
}

bool InMatch() { return g_inMatch; }
bool Playing() { return g_playing; }

std::optional<int32_t> Recall(uint32_t key) {
    const auto found = g_numbers.find(key);
    return found == g_numbers.end() ? std::nullopt : std::optional(found->second);
}

bool Remember(uint32_t key, std::optional<int32_t> value) {
    if (!value) g_numbers.erase(key);
    else if (g_numbers.size() >= kMostNumbers && !g_numbers.contains(key)) return false;
    else g_numbers[key] = *value;
    return true;
}

uint64_t Chance() { return uint64_t{g_seed} << 32 | (g_playing ? Memory::Read32(kTurnCount) + 1 : 0); }

void TurnBegins() {
    if (!g_inMatch) return;
    g_playing = true;
    // A quick save is made in a turn that has begun already, and it begins again when the match goes on.
    const int32_t turn = static_cast<int32_t>(Memory::Read32(kTurnCount)) + 1;
    if (turn == g_told) return;
    g_told = turn;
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
    g_told = 0;
    g_numbers.clear();
    if (Memory::Read32(saved + At(0)) != kMagic) return;    // from a match without mods
    g_seed = Memory::Read32(saved + At(1));
    g_told = static_cast<int32_t>(Memory::Read32(saved + At(2)));
    // Every PC has the same mods in an online match. One that failed only here, on a board that was out of step or because
    // this PC was slow, has to go on, or the match would be out of step again at once.
    if (auto* host = FsMods::RunningMods(); host && OnlineMatch::Playing()) {
        host->switchOff(Memory::Read32(saved + At(kSwitchedOff)));
        FsMods::WriteLog();
    }
    for (uint32_t word = kFirstPair; word + 1 < kWords; word += 2)
        if (const uint32_t key = Memory::Read32(saved + At(word)); key != 0) g_numbers[key] = static_cast<int32_t>(Memory::Read32(saved + At(word + 1)));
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
