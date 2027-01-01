// Plays the menus and the match faster than the original, and at 60 frames per second; see src/hle/fs_speed.cpp.
#pragma once

#include <cstddef>
#include <cstdint>

namespace FsSpeed {

// Tell it about the buttons held this game frame: the menus only hurry while the player is doing something.
void NoteButtons(uint32_t held);

// The settings, for the game's own menus. Next takes the value after this one, or the first again, and
// saves it. With a step of -1 or 1 it goes one down or up, and stays at the end.
enum class What { Menus, Match, Pictures };
int Get(What what);
void Next(What what, int step = 0);

// A match can have a speed of its own, 1 to 3, in place of this player's setting, which stays as it is. One with others
// runs at the host's speed on every computer.
int HostSpeed();                // what the host sends: the speed set for the match, or their own
void SetShared(int speed);      // before the match starts, or when the host changes the speed
void ClearShared();             // it is over: back to this player's own settings
// How many decisions of the others have arrived but are not played yet. Tell it whenever that changes.
void SetWaiting(std::size_t decisions);

// The "Game speed" window, opened from the menu bar (F10).
void DrawSettings();

} // namespace FsSpeed
