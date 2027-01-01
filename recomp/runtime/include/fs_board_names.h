// A community board's own names for its districts. custom_boards.cpp has the natives for the game's functions and asks
// here first. Shop names have their own natives.
#pragma once

#include <cstdint>

#include "abi_bridge.h"

namespace FsBoardNames {
// Game::uitext::get_area_name(int) runs next. Gives the board's name instead, if it has one.
bool GiveDistrictName(CpuContext* ctx);
// Message::Manager::GetMessage has answered with this message.
void ChangeMessage(CpuContext* ctx, uint32_t message);
} // namespace FsBoardNames
