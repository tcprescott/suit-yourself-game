// What makes the game stand still: the Mii maker, which covers the game's window, and "Pause" in the menu. Everything
// here runs on the game's thread.
#pragma once

namespace GameHold {

// Whether something other than the game takes up the game's whole window.
bool Covered();

bool Paused();
void SetPaused(bool paused);
// Pauses until the next press of any button of the game, for a menu of the game.
void PauseUntilPress();
// What this player chose. In a match with others, that alone may not pause it.
bool WantsPause();

// For the end of a game frame: true for as long as the game must wait there.
bool Hold();
// Whether it is waiting there now.
bool Held();

// Within ImGui's frame: says that the game is paused, or who has gone from an online match.
void DrawNotice(float top);

// The player is closing the game. True when that has to wait for an answer about unsaved changes in the board editor
// or the Mii maker; the game exits by itself afterwards.
bool HoldExit();

} // namespace GameHold
