// What mods change about buildings on vacant plots, and about districts. fs_board_rules.cpp has some of the wrappers of
// the game's functions, and calls these.
#pragma once

#include <cstdint>

#include "abi_bridge.h"

namespace FsModBuildings {
// What scripts call the building on a square of this type, or nullptr if there is none.
const char* Name(uint8_t type);
// Around Gm::Place::SetType, for a three-star shop.
void BeforeThreeStarShop();
void AfterThreeStarShop(CpuContext* ctx, uint32_t place);
// What owning so many of a district's shops does, where 256 is 100%. The name is "price" or "investment".
uint32_t DistrictBonus(const char* name, uint32_t shops, uint32_t owned, uint32_t times);
} // namespace FsModBuildings
