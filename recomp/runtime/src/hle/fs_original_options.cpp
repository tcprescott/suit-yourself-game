// The settings of the game's own options, read and changed without its screen (Game::OutOptionMenuUI, whose ReadGSI and
// WriteGSI show where they are): in the match settings, in the sound managers, and in the player's save.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_original_options.h"

#include <algorithm>

#include "fs_guest.h"
#include "fs_match_entry.h"
#include "memory.h"

namespace FsOriginalOptions {
namespace {
constexpr uint32_t kMusic = 0x80814B94, kEffects = 0x80814BB8;    // of Game::BGMManager and Game::SeManager
// Game::GAMESELECT_INFO, and the same in Flag::SaveData's user info
constexpr uint32_t kPace = 0x22D, kSavedPace = 0x34;
constexpr uint32_t kMusicVolume = 0x22F, kSavedMusic = 0x36, kEffectsVolume = 0x230, kSavedEffects = 0x37;

bool g_changed = false;                  // the save doesn't have it yet
bool g_newMusic = false, g_newEffects = false, g_writing = false;
int g_music = 0, g_effects = 0;

int32_t User() { return static_cast<int32_t>(Memory::Read32(0x804AC788u + 4)); }    // Flag::SaveData::GetCurrentUser

void Keep(uint32_t setting, uint32_t saved, int value) {
    if (const uint32_t settings = FsMatchEntry::Settings()) Memory::Write8(settings + setting, static_cast<uint8_t>(value));
    if (const int32_t user = User(); user >= 0)
        Memory::Write8(0x804AC788u + 0x20 + static_cast<uint32_t>(user) * 0xE780u + saved, static_cast<uint8_t>(value));    // GetUserInfoAccess
    g_changed = true;
}
} // namespace

int Pace() {
    const uint32_t settings = FsMatchEntry::Settings();
    return settings == 0 ? 0 : std::min<int>(Memory::Read8(settings + kPace), 2);
}
void SetPace(int pace) { Keep(kPace, kSavedPace, pace); }

int Music() { return g_newMusic ? g_music : std::clamp(static_cast<int>(Memory::Read32(kMusic)), 0, 4); }
void SetMusic(int volume) {
    g_music = volume;
    g_newMusic = true;
    Keep(kMusicVolume, kSavedMusic, volume);
}

int Effects() { return g_newEffects ? g_effects : std::clamp(static_cast<int>(Memory::Read32(kEffects)), 0, 4); }
void SetEffects(int volume) {
    g_effects = volume;
    g_newEffects = true;
    Keep(kEffectsVolume, kSavedEffects, volume);
}

void EachFrame(CpuContext* ctx) {
    if (!g_newMusic && !g_newEffects) return;
    const FsGuest::Stack stack(ctx);
    if (g_newMusic) FsGuest::Call(ctx, 0x8003B548u, {static_cast<uint32_t>(g_music)});      // BGMManager::SetVolume
    if (g_newEffects) FsGuest::Call(ctx, 0x8003CE90u, {static_cast<uint32_t>(g_effects)});    // SeManager::SetVolume
    g_newMusic = g_newEffects = false;
}

bool Saving(CpuContext* ctx, uint32_t scene) {
    const FsGuest::Stack stack(ctx);
    if (g_writing) {
        g_writing = FsGuest::Call(ctx, 0x802164F0u, {}) == 0;    // SaveLoad::NowSaving::IsEnd
        return g_writing;
    }
    if (!g_changed) return false;
    g_changed = false;
    const int32_t user = User();
    if (user < 0) return false;    // nobody's save is open
    FsGuest::Call(ctx, 0x80216400u, {scene, 0xFFFFFFFFu, 1u << user});    // NowSaving::Write
    return g_writing = true;
}
} // namespace FsOriginalOptions
