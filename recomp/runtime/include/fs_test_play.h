// A match for a test, at once and without the screens in between: "Test play" in the board editor, with player 1
// against three computer players on the edited board, and the test menu. Everything here runs on the game's thread.
// See recomp/docs/board-editor.md and recomp/docs/test-menu.md.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "fs_match_entry.h"
#include "matchsetup/setup.h"

struct CpuContext;

namespace FsTestPlay {

// Starts a match on a saved board, given by its .yaml file in UTF-8. The game leaves for it in its next frames.
// Returns why it can't, or nothing.
std::string Start(const std::string& yaml);
// The same by any match setup and with any players.
using Players = std::array<FsMatchEntry::Seat, 4>;
std::string Start(const matchsetup::Setup& setup, const Players& players);
// Why no test match can start right now, or nothing.
std::string NotNow();

// Whether the match being played, or whose results are open, is such a test. It can't be saved.
bool Playing();

// ---- For the wrappers ----
void MatchStarting(CpuContext* ctx);    // after the match setup, before the custom boards
void MatchEnding();
uint32_t MenuOpens(uint32_t scene);     // a screen of the menus is about to be made; gives the one to make

} // namespace FsTestPlay
