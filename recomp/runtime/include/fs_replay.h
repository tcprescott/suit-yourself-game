// Plays a match again from its match log. See recomp/docs/match-log.md.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "fs_audience_vote.h"

namespace Replay {

// Before the match is made: gives it the seed and the settings of the replay that was picked.
void MatchStarting();
// Before anything else in a frame of the match: its random numbers, if it was an online match.
void BeforeStep();
// Before each frame of the match: hands the game the next decision when it is due.
void BeforeFrame(uint32_t progress);
void MatchEnding();
// A screen of the menus is about to be made; gives the one to make. The player's save data and settings come back.
uint32_t MenuOpens(uint32_t scene);
// Whether the match being played, or whose results are open, began as a replay. Nothing of it is saved, not even when
// the players have taken over.
bool IsReplay();
// Whether it still plays itself.
bool Playing();
// What the audience chose when it was asked for the nth time, from the recording. Nothing without one.
std::optional<FsAudience::Votes> AudienceVotes(uint32_t number);
// An arcade game opens in a match that is not online. It gets the seed for what it hides: a new one, or the recorded one.
void ArcadeOpens();

// The matches that can be played again, newest first.
struct Match {
    std::string path, name;    // the name has its time and board
};
std::vector<Match> Matches();
// The next match that starts will be this one; with an empty path, a match of its own again. If it can't be played, a
// window says why, and the answer is false. `atOnce`: the match starts now, without the screens of Free Play.
bool PlayNext(const std::string& path, bool atOnce = false);

// The list of matches, under the match log's switch.
void DrawSettings();

} // namespace Replay
