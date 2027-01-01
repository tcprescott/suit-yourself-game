// The board editor (libs/boardeditor), in a window of its own beside the game. Everything here runs on the game
// thread.
#pragma once

namespace BoardEditor {

// Opens the window, or brings it to the front.
void Open();

// The player is closing the game. True when that has to wait for an answer about unsaved changes; the game exits by
// itself afterwards.
bool HoldExit();

} // namespace BoardEditor
