// What mods keep for a match (game.memory and player.memory), and the number their chance starts from.
//
// Both have to follow the match wherever it goes: a turn that is played again after a repair online, a quick save, a
// saved moment. All of those use the bytes of Gm::Board::SaveGame, so this travels in them, in a place that the game
// saves but never uses: the net worth graph of the three guests, who have none. Without mods nothing is written there.
// Everything here runs on the game thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

struct CpuContext;

namespace FsModMemory {

constexpr std::size_t kMostNumbers = 382;   // what fits, for all mods together

// Call right before a match is made, once its random numbers are in place, and when it is over.
void MatchStarting();
void MatchEnding();
// Between those two.
bool InMatch();
// Whether the first turn has begun, so that the players and squares are there.
bool Playing();

std::optional<std::int32_t> Recall(std::uint32_t key);
bool Remember(std::uint32_t key, std::optional<std::int32_t> value);
// The same on every PC in the match, and another number each turn.
std::uint64_t Chance();

// Gm::Board::BeginTurn has run: tells the mods, once for each turn.
void TurnBegins();
// Gm::Board::LoadGame is about to read a saved match, and has read these bytes, at an address of the game's (0 if it
// could not). It sets up each player with the cash they had, which is no start of a match.
void Loading();
void Loaded(std::uint32_t saved);
bool IsLoading();
// Whether these bytes of a saved match have something of ours, and where: for each of the three parts, `size` bytes.
struct Parts {
    std::size_t first, apart, size, count;
};
constexpr Parts kParts{0x124 + 4 * 0x4B0 + 0x3C, 0x4B0, 0x400, 3};
bool HasNumbers(const std::vector<std::uint8_t>& state);

} // namespace FsModMemory
