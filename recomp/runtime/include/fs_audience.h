// The audience: people with a phone in the room who have no place in the match. A mod can ask them something (game.ask) and
// hears what they chose (audience_chose). Without such a mod there is no audience. See recomp/docs/modding/audience.md.
//
// A match never waits for votes. They are counted once, as the turn that ends the vote begins, and the result is the same
// on every PC: online the host counts and sends it, and a replay has it from the match log. The open question is part of
// the match, so it is kept in the memory of mods (fs_mod_memory.h). Everything here runs on the game thread.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "fs_audience_vote.h"

struct CpuContext;

namespace FsAudience {

// For mods, where they may change memory: see scripting::GameView.
bool Ask(const scripting::Question& question);
bool GiveCard(int player, int card);
// Takes the card that a player was given, or 0, when they have stopped somewhere.
int TakeCard(int player);
// Whether a key in the memory of mods is one of ours, so that no mod can write there.
bool Reserved(uint32_t key);

// A turn has begun, before mods are told.
void TurnBegins(int32_t turn);
// Before a step of an online match: false while the host's count hasn't arrived.
bool Ready();
// Before a step of any match: tells mods what the audience chose, if that is due.
void BeforeStep(CpuContext* ctx);

// What the phones are asked now, if this PC counts their votes.
struct Poll {
    uint32_t number;
    int32_t closes;
    std::string text;
    std::vector<std::string> choices;
};
std::optional<Poll> Now();

} // namespace FsAudience
