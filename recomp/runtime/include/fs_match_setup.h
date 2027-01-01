// Plays a match by a match setup (libs/matchsetup): its board, rules, speed and mods, instead of this player's. The
// player's own settings come back afterwards. Everything here runs on the game thread. See hle/fs_match_setup.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "boardfile/settings.h"
#include "matchsetup/setup.h"

namespace FsMatchSetup {

// When a setup starts to count.
enum class From {
    FreePlay,     // the players choose their characters in Free Play, and the match starts where the list of boards would be
    NextMatch,    // whichever way the next match is made
};
// The next match is played by this one. Returns why it can't be, or nothing.
std::string Use(const matchsetup::Setup& setup, From from);
// Forgets it, and puts back the player's own settings. The menus do this by themselves after the match.
void Clear();
// The setup of the match being played, or nullptr. The move timer reads its moveSeconds here.
const matchsetup::Setup* Current();

// The match that is about to be made, however it was chosen, with its board and the scripts that will run in it. It can
// be one that a setup can't hold, which matchsetup::check() tells.
matchsetup::Setup Chosen();

// A setup to begin with, on one of the game's boards: the player's own match speed, and the board's own target.
matchsetup::Setup Fresh(matchsetup::Rules rules, int board);
// The target and the ready cash that a board of the game has by itself.
int UsualTarget(matchsetup::Rules rules, int board);
int UsualCash(matchsetup::Rules rules, int board);
// A custom board as a setup holds it.
matchsetup::CustomBoard Whole(boardfile::BoardSettings settings, const std::vector<boardfile::Board>& layouts);
// The name of a setup's board, in the game's language where the board has it.
std::string BoardName(const matchsetup::Setup& setup);

// ---- For the wrappers ----
uint32_t LeavingFor(uint32_t scene);    // the menus go to this screen; gives the one to go to
void MatchStarting();                   // after the replay, before the custom boards
void MatchEnding();
uint32_t ReadyCash(uint32_t cash);      // what the board starts everyone with

} // namespace FsMatchSetup
