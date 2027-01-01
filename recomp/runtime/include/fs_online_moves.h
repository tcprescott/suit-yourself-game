// What a player elsewhere may do on the screen that is open. The game never asks: its screens take what comes from
// another computer as it is, because its own copy would only have sent what the screen allows.
#pragma once

#include <cstdint>
#include <vector>

#include "abi_bridge.h"

namespace OnlineMoves {
// For Game::GameInputUI after its ProcVirtualKey(). Only looks at what this screen would take now, because others can
// look at the same decision in the same frame.
bool Allowed(CpuContext* ctx, uint32_t input);

// Whether the game can take the numbers in this decision without reading or writing past the end of its lists. It
// says nothing about the rules. For the screens that run outside the match's own step, where Allowed() isn't asked.
bool InRange(uint32_t input);

// The squares that the piece whose turn it is can walk to next, without the one it came from.
std::vector<int32_t> Ways(CpuContext* ctx);

}  // namespace OnlineMoves
