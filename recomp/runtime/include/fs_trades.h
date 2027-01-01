// How many trades a player may offer the same player in one turn. See recomp/docs/seats.md.
//
// Every machine of a match counts the offers itself, so they all have to use the same number.
#pragma once

#include <cstdint>
#include <string>

namespace FsTrades {

constexpr int kMost = 9;

// Offers to the same player per turn; 0 for no limit.
int Limit();
// The player's own choice, which is kept in Config.toml.
void Set(int limit);
// For the match that starts next, from the host or a preset, until ClearForMatch.
void SetForMatch(int limit);
void ClearForMatch();
bool IsSetForMatch();

// Whether `from` may offer `to` another trade in this turn. Seats count from 0.
bool MayOffer(int from, int to);

void MatchStarting();

// For the game's menu window (fs_seats.cpp). `look` is what it opens with, the number of rows in the last 12 bits.
// True when it should say `Refusal()` instead of asking whether to make the offer; then only its last row is left.
bool OnlyRow(uint32_t& look);
std::string Refusal();
// For each row as the game fills the menu (fs_saved_matches.cpp): whether it stays, and then where.
bool KeepRow(int32_t answer, uint32_t& row);

} // namespace FsTrades
