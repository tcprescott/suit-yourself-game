// The mod editor (libs/modeditor), in a window of its own beside the game. Everything here runs on the game thread.
#pragma once

#include <string>

namespace ModEditor {

// Opens the window, or brings it to the front, and then the mod with this name, if any.
void Open(const std::string& mod = {});

// The player is closing the game. True when that has to wait for an answer about unsaved changes; the game exits by
// itself afterwards.
bool HoldExit();

} // namespace ModEditor
