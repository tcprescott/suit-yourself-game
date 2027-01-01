// Steps of a player's stop that more than one of the board features takes part in. fs_event_squares.cpp has the
// natives and calls these.
#pragma once

#include "abi_bridge.h"

namespace FsBoardRules {
void BeforeStop(uint32_t step);    // GPProcMoveStop::ProcStop runs next
void AfterStop();
void ChangeMode(CpuContext* ctx);    // GameProgress::changeMode runs next, with the numbers that are in ctx
} // namespace FsBoardRules
