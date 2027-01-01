// What the venture cards need from a board, and where they take players. Not for use from outside.
#pragma once

#include <vector>

#include "boardfile/board.h"

namespace boardfile {

// Whether this card can take the player who draws it to a square of this type.
bool cardLeadsTo(int card, SquareType type);

// Whether it always takes that player away from where they are.
bool cardAlwaysMoves(int card);

// The types of square that the game looks for when the card is drawn. If the board lacks one, the game can stop.
std::vector<SquareType> squaresForCard(int card);

} // namespace boardfile
