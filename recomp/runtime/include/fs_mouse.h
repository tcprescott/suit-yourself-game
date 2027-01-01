// The mouse in the game's own screens; see hle/fs_mouse.cpp.
#pragma once

#include <cstdint>

struct CpuContext;

namespace FsMouse {

// Looks at the button prompts on screen, once per frame after FsInput::TakeButtons and before the game reads
// its buttons. Returns the buttons of the one that was clicked.
uint32_t TakePrompt();
// For a Game::MenuWindowUI that the game doesn't run: the line that the mouse has just gone to, or -1.
int32_t PointedLine(CpuContext* ctx, uint32_t menu);
// Where the lines of that window end at the right, and where they begin and end from top to bottom: -1 to 1 across the
// game's picture, y down, as for the mouse.
struct Edges { float right = 0, top = 0, bottom = 0; };
bool FindLines(CpuContext* ctx, uint32_t menu, Edges& edges);

} // namespace FsMouse
