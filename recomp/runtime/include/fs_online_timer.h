// The time limit in an online match, which the host chooses with the room (OnlineRoom::MoveSeconds). A player has it once
// for their whole turn. When it is up, the computer finishes that turn, and the player has the next one again. Only the
// time in which the match waits for the player counts. What somebody is asked in another player's turn has a short limit
// of its own. See recomp/docs/online-play.md.
//
// The clock that counts is the one of the player's own computer. It sends what is left with each decision, so that all
// the others show the same.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "fs_turn_limit.h"

namespace OnlineTimer {

void MatchStarting();
// `turn` counts the turns of all players from 0, and `seat` plays it.
void TurnBegins(uint32_t turn, int seat);
// Everybody goes back to the beginning of this turn. `whole` is whether this copy has seen the match from its start.
void TurnAgain(uint32_t turn, uint8_t attempt, bool whole);
// Once a frame while a match with others is played.
void EveryFrame();
// A screen of the match looks for a press: Game::GameInputUI.
void Looks(uint32_t input);

// What travels with a decision of this seat, which was made here.
constexpr uint16_t kNoTime = 0xFFFF;
struct Stamp {
    bool up = false;            // the computer decided, because the player's time was up
    uint16_t left = kNoTime;    // of the turn, in tenths of a second
    bool extra = false;         // with the extra time, which has been used in this turn
};
Stamp For(int seat);
// A decision from another computer has been used. `asks` is whether it answers a question of the match, rather than only
// closing a message.
void Took(int seat, const Stamp& stamp, bool asks);

// The player of a seat uses extra time in a turn, as their computer says. False if that can't be.
bool Extends(int seat, uint32_t turn, uint8_t attempt);

struct Clock {
    int seat = 0;
    std::string name;
    double left = 0;
    bool runs = false;
    bool up = false;        // the computer finishes this turn
    int extra = -1;         // how often the player can still use extra time; -1 is nothing to show
};
// The clock that everybody sees now, if there is one.
std::optional<Clock> Now();
// "Anna: 1:07", or that the computer finishes the turn. Empty without a clock.
std::string Text(const Clock& clock);
constexpr double kHurry = 10;    // from here on it is red

} // namespace OnlineTimer
