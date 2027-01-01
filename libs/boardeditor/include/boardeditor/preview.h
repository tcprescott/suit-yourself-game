// A small picture of a board, for lists and the like.
#pragma once

#include <imgui.h>

#include "boardfile/board.h"

namespace boardeditor {

// Draws the whole board as large as fits between `a` and `b`, in the editor's look.
void drawPreview(ImDrawList* dl, ImVec2 a, ImVec2 b, const boardfile::Board& board);

} // namespace boardeditor
