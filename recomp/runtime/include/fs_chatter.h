// How much the characters say during a match; see docs/character-chat.md and src/hle/fs_chatter.cpp.
#pragma once

#include <cstdint>

#include "matchsetup/setup.h"

namespace FsChatter {
using matchsetup::Chat;

// The player's own choice, which is no chat unless they chose otherwise. Set saves it.
Chat Get();
void Set(Chat chat);

// One choice for everyone in a match with others, or for one that is played again: each remark is a window that takes
// a decision to close. From before the match is made until it is over.
void SetShared(Chat chat);

// ---- For the wrappers of the match, on the game's thread ----
void MatchStarting();    // after everything that writes the match settings, before the match log reads them
void BeforeFrame(uint32_t progress);
void MatchEnding();

} // namespace FsChatter
