// Matches with friends that were saved to go on with later: one file each in `saved-matches`, beside Config.toml.
// See fs_saved_matches.cpp.
#pragma once

#include <cstdint>
#include <filesystem>

struct CpuContext;

namespace SavedMatches {

std::filesystem::path Folder();

// ---- For custom_boards.cpp, which has the wrappers ----
// Each does the work of one of the game's functions for a match with friends, and answers false for any other match.
bool Save(CpuContext* ctx);        // Flag::SaveData::SetupSuspendData(user, slot, info)
bool ReadInfo(CpuContext* ctx);    // Flag::SaveData::SuspendDate2GSI(user, slot, info)
bool IsThere(CpuContext* ctx);     // Flag::SaveData::IsSuspendData(user, slot)

// The game leaves a screen (Game::GameSequenceManager::ChangeScene): adds the question whether to go on.
void NextScene(CpuContext* ctx);

// ---- For fs_seats.cpp, which has the wrappers of the menu "Other" ----
bool OtherMenuOpens(CpuContext* ctx);    // before the game fills it: whether it gets one entry more, "Quick save"
void OtherMenuIsOpen();

} // namespace SavedMatches
