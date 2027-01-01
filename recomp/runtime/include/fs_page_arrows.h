// The pages of the game's lists of records, which have a name between two green arrows; see hle/fs_page_arrows.cpp.
#pragma once

#include <cstdint>

struct CpuContext;

namespace FsPageArrows {
// Both come from hle/fs_mouse.cpp, which runs before each screen of the game. The first is for every screen that is
// open, the second for the arrows while they show. `clicked` is -1 for the left arrow, 1 for the right one, or 0.
void NoteList(uint32_t screen);
void EachFrame(CpuContext* ctx, int clicked);
} // namespace FsPageArrows
