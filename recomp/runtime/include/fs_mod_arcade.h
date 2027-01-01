// Mods that change what an arcade game hides and gives (event arcade_setting). Called where fs_online_arcade.cpp has the
// game lay it out. The Dart of Gold's part, fs_mod_darts.cpp, has all its calls in itself.
#pragma once

#include <cstdint>

// The game has drawn which set of six blocks it uses and their order, in the 7 bytes at `drawn`.
namespace FsMods::MemoryBlock { void Change(uint32_t drawn); }

// Game::Slot::System at `system` has its cubes, and has drawn at which face each will stop.
namespace FsMods::RoundTheBlocks { void Ask(uint32_t system); void Change(uint32_t system); }

// The game opens.
namespace FsMods::Slurpodrome { void Change(); }
