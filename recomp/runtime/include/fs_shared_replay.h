// Plays an online match again: gives the game what all players drew together, from the match log (fs_shared_log.h). Called
// by fs_replay.cpp, which hands over the decisions, and where an online match would make a draw.
#pragma once

#include <cstdint>
#include <optional>

#include "abi_bridge.h"
#include "fs_online_auction.h"
#include "fs_shared_log.h"

namespace SharedReplay {

// The match that is made now is such a replay, and its rules start with these random numbers.
void Start(SharedLog::Recorded recorded, const SharedLog::RandomState& seed);
// Another match is made, or the menus open.
void Clear();
// The recording is over, and the match goes on: the computer plays for those who aren't here.
void HandOver();
// Whether this match began as one. Its cards are still drawn as they are chosen after the players have taken over.
bool On();

// Around each frame of the match. The first says whether a bid has been handed over.
bool BeforeStep();
void AfterStep(CpuContext* ctx, uint32_t progress);
// A decision of the recording was used.
void Taken(int mode);
void TurnBegins();
void DrawCard(uint32_t board, uint32_t place);

// The next arcade game's layout, or nothing if the log hasn't got it, and what was drawn after the choice in that game.
std::optional<SharedLog::Hash> ArcadeOpens();
std::optional<SharedLog::Hash> ArcadeChoice();

// The auction in which they bid now, if there is one.
std::optional<OnlineAuction::Now> Auction();
void AuctionOver();
// In frames of the recording: when the last auction whose end has been handed over ended, or 0, and when the next one will.
// Presses in the auction's windows are only kept in order if they stay on their side of its end.
uint32_t AuctionEnded();
std::optional<uint32_t> AuctionWillEnd();

} // namespace SharedReplay
