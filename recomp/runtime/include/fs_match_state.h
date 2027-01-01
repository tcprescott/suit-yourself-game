// The whole state of a match between two turns, as bytes: cash, shops, stock, suits, positions, venture cards, the
// switch and the random numbers. For saving a match, and for putting a machine right that is out of step online.
//
// It is what the game itself keeps in a quick save (Gm::Board::SaveGame), so it leaves out the match settings, the
// menus and everything about pictures and sound. Take and restore it before a player rolls: what happens within a
// turn is not in it. Everything here runs on the game thread.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct CpuContext;

namespace MatchState {

using Random = std::array<uint32_t, 4>;    // the state of Gm::Random

// The most bytes a state can have: a board with 128 squares.
constexpr uint32_t kMostBytes = 0x227Cu + 0x28u * 127u;

// The match as it is now. Empty if it can't be taken.
std::vector<uint8_t> Take(CpuContext* ctx);

// The random numbers in a state. They can be changed before it is restored.
Random GetRandom(const std::vector<uint8_t>& state);
void SetRandom(std::vector<uint8_t>& state, const Random& random);

// Why this state can't be put on the board that is being played; empty if it can. The bytes may come from a stranger:
// afterwards no number in them can make the game read or write where it shouldn't.
std::string Problem(const std::vector<uint8_t>& state);

// Puts the state on the board, if Problem finds nothing. The board number stays, because machines count custom boards
// differently. The pieces and signs on screen are the caller's to refresh.
bool Restore(CpuContext* ctx, const std::vector<uint8_t>& state);

// A number that is the same on two machines when the rules would go on in the same way. Left out are the random
// numbers, the board's number and the net worth graph. What mods keep for the match is in it (fs_mod_memory.h).
uint64_t Hash(std::vector<uint8_t> state);

void Test(CpuContext* ctx);    // only with FS_TEST_MATCH_STATE=1

} // namespace MatchState
