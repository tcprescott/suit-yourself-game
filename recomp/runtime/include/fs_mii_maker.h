#pragma once

#include "mii/mii.h"

#include <optional>

// The Mii maker over the whole window of the game. While it is open it has the window's keys and fonts, and the game
// stands still (fs_game_hold.h).
namespace FsMiiMaker {
void Open(std::optional<mii::Mii> mii);     // to change this one, or to make a new one
bool IsOpen();
void BetweenFrames();
void Draw();
bool HoldExit();    // true when the player should first answer a question about unsaved changes
} // namespace FsMiiMaker
