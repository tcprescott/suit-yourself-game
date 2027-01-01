// Changes to a board that affect how its squares refer to each other.
#pragma once

#include <vector>

#include "boardfile/board.h"

namespace boardfile {

// Whether Square::param names another square.
bool paramIsSquare(SquareType type);

// Back streets and one-way alley doors that lead to a square that doesn't exist: gives each the first square that a
// player can walk to from there, or else the first of the board. Returns how many there were.
int repairWarps(Board& board);

// These act on every layout of a board, because square numbers must match
// between layouts. They keep paths, warps and lifts pointing at the same squares.

// What pointed at a removed square is cleared.
void removeSquares(std::vector<Board>& layouts, const std::vector<int>& squares);

// Gives a square another number, and moves those in between by one. Players
// start on square 0.
void renumberSquare(std::vector<Board>& layouts, int from, int to);

} // namespace boardfile
