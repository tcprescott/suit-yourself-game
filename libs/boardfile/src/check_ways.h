// Part of checkBoard: whether players can get to everything that a match needs. Not for use from outside.
#pragma once

#include <vector>

#include "boardfile/check.h"

namespace boardfile {

// Adds what it finds to `issues`, which already holds the other problems of the board.
void checkWays(const std::vector<Board>& layouts, const Limits& limits, std::vector<Issue>& issues);

} // namespace boardfile
