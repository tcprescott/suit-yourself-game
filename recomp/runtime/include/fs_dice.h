// The dice of a match, for the "Dice rolls" page of the results (hle/fs_results_page.cpp). Every roll is kept, whether
// the match log is on or not. Everything here runs on the game thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace FsDice {

struct Roll {
    enum Kind { Free, Fixed, Prize };    // Fixed: a card chose or limited it. Prize: for money or stocks, not for moving.
    int turn = 0, player = 0, value = 0;
    Kind kind = Free;
};

const std::vector<Roll>& Rolls();
// False when the match was resumed and its first rolls are not known here.
bool Complete();
// How long the match has been played, or -1 when it was resumed and that isn't known here.
int Seconds();

// Before the match is made.
void MatchStarting();
// Around GameProgress::RollDice. Before returns the kind the roll will have.
Roll::Kind BeforeRoll(uint32_t progress);
void Rolled(Roll::Kind kind, int value);
// The game makes a quick save. The file then has the time up to now, and not only up to the last roll.
void Suspended();
// The board was loaded: a match that was suspended goes on, or this one goes back to an earlier point.
void Restored();
// The match is over, so nobody will resume it.
void Finished();

// The standings and every roll as plain text, to paste in a chat.
std::string Report();

} // namespace FsDice
