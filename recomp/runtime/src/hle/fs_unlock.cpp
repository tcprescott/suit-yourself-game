// Makes every board and character available, whatever the save has unlocked.
//
// The save is left alone: it still starts with what the original starts with, and winning still unlocks things in it.
// So a player who turns this off is where they would have been without it. That takes two answers to "is it unlocked?":
// yes for the menus, and the save's own while the game starts a new save or works out what a match has unlocked.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <atomic>
#include <cstdint>
#include <string>

#include <toml.hpp>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_unlock.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "runtime_config.h"

namespace FsUnlock {
namespace {
constexpr const char* kSection = "unlock";
constexpr const char* kName = "everything";

bool Load() {
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        if (file.is_table() && file.contains(kSection)) {
            const toml::value& section = file.at(kSection);
            if (section.is_table() && section.contains(kName) && section.at(kName).is_boolean())
                return section.at(kName).as_boolean();
        }
    } catch (const std::exception&) {
        // No settings yet, or none that can be read: the default.
    }
    return true;
}

std::atomic<bool>& Setting() {
    static std::atomic<bool> everything{Load()};
    return everything;
}

int g_savesOwn = 0; // above 0 while the game needs to know what the save itself has unlocked

bool Open() { return g_savesOwn == 0 && Everything(); }

void WithSavesOwn(CpuContext* ctx, void (*next)(CpuContext*)) {
    ++g_savesOwn;
    (*next)(ctx);
    --g_savesOwn;
}
} // namespace

bool Everything() { return Setting(); }

void Set(bool everything) {
    Setting() = everything;
    RuntimeConfigFile::WriteSetting(kSection, kName, everything ? "true" : "false");
}

// ---- what the menus ask ----

// Game::GameSequenceDataAdapter::IsMapReleased(int). Custom boards have nothing to unlock.
extern "C" void FS_IsMapReleased(CpuContext* ctx) {
    if (CustomBoards::IsDownloadEntry(ctx->gpr[3])) { ctx->gpr[3] = 0; return; }
    if (Open() || CustomBoards::IsCustom(ctx->gpr[3])) { ctx->gpr[3] = 1; return; }
    static const auto next = ::GuestFunctions::NextTranslation(0x8020F7A4u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF020F7A4, FS_IsMapReleased, "FS_IsMapReleased");

// Game::IsDefaultUnlockMap(int). The board list asks this first when nobody has chosen a save.
extern "C" void FS_IsDefaultUnlockMap(CpuContext* ctx) {
    if (!CustomBoards::IsDownloadEntry(ctx->gpr[3]) && (Open() || CustomBoards::IsCustom(ctx->gpr[3]))) {
        ctx->gpr[3] = 1;
        return;
    }
    static const auto next = ::GuestFunctions::NextTranslation(0x801E7238u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E7238, FS_IsDefaultUnlockMap, "FS_IsDefaultUnlockMap");

// Game::GameSequenceDataAdapter::IsTalentReleased(EN_AVATAR_BODY_ID)
extern "C" void FS_IsTalentReleased(CpuContext* ctx) {
    if (Open()) { ctx->gpr[3] = 1; return; }
    static const auto next = ::GuestFunctions::NextTranslation(0x80210A10u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0210A10, FS_IsTalentReleased, "FS_IsTalentReleased");

// Game::GameSequenceDataAdapter::GetAvatarUnlockTrigger(EN_AVATAR_BODY_ID): the board to win on or finish, and which of
// the two. -1 and -1 mean that the character is there from the start, which is all the list of characters asks when
// nobody has chosen a save.
extern "C" void FS_GetAvatarUnlockTrigger(CpuContext* ctx) {
    if (Open()) { ctx->gpr[3] = ctx->gpr[4] = 0xFFFFFFFFu; return; }
    static const auto next = ::GuestFunctions::NextTranslation(0x802109F8u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF02109F8, FS_GetAvatarUnlockTrigger, "FS_GetAvatarUnlockTrigger");

// ---- what goes into the save ----

// Flag::SaveData::ClearUserInfo(UserIndex): a new save, with what is there from the start.
extern "C" void FS_ClearUserInfo(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8001290Cu);
    WithSavesOwn(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF001290C, FS_ClearUserInfo, "FS_ClearUserInfo");

// Game::CanUnlockAvatar(EN_AVATAR_BODY_ID) and Game::CanUnlockMap(int): after a match, for each that is still locked.
extern "C" void FS_CanUnlockAvatar(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E7178u);
    WithSavesOwn(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E7178, FS_CanUnlockAvatar, "FS_CanUnlockAvatar");

extern "C" void FS_CanUnlockMap(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E729Cu);
    WithSavesOwn(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E729C, FS_CanUnlockMap, "FS_CanUnlockMap");

// Game::SetAvatarUnlock(EN_AVATAR_BODY_ID) and Game::SetMapUnlock(int) write it down and mark it as new. It isn't new to
// a player who had it all along, so then only the first half is done: SetTalentReleased or SetMapReleased(id, true).
extern "C" void FS_SetAvatarUnlock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E7F2Cu);
    static const auto release = ::GuestFunctions::NextTranslation(0x80210A70u);
    if (!Everything()) { (*next)(ctx); return; }
    ctx->gpr[4] = 1;
    (*release)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E7F2C, FS_SetAvatarUnlock, "FS_SetAvatarUnlock");

extern "C" void FS_SetMapUnlock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801E7F68u);
    static const auto release = ::GuestFunctions::NextTranslation(0x8020F8E8u);
    if (!Everything()) { (*next)(ctx); return; }
    ctx->gpr[4] = 1;
    (*release)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E7F68, FS_SetMapUnlock, "FS_SetMapUnlock");

} // namespace FsUnlock
