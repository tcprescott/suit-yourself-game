// Works out which squares connect, from where they are on the board.
//
// Ported from Fortune Avenue (GPL-3.0), see README.md for the credits.
#pragma once

#include <vector>

#include "boardfile/board.h"

namespace boardfile {

// Connects neighboring squares, shortest gaps first. Three squares never all
// connect to each other, which keeps corners from being cut. Players can't turn
// back, so each path leads to every neighbor except the one they came from.
//
// `only` limits the change to those squares. Leave it empty for the whole board.
// Lifts, Magmalice and one-way alleys keep the special links they already have.
void autopath(Board& board, const std::vector<int>& only = {});

// Fortune Avenue's "advanced" way: connects each square to what lies north,
// south, west and east of it, or diagonally where there is nothing straight. It
// uses the range and tolerance in Board::editor, and only allows the turns set
// in Square::autopathTurns.
//
// Returns the squares it left alone because they have more than 4 neighbors.
std::vector<int> autopathByTurns(Board& board, const std::vector<int>& only = {});

// Sets autopathTurns from the paths that the squares have now, so that
// autopathByTurns keeps them.
void learnTurns(Board& board, const std::vector<int>& only = {});

} // namespace boardfile
