// The screens behind "Play Online" in the main menu.
#pragma once

#include "fs_game_menu.h"

namespace OnlineMenu {
const FsGameMenu::Screen& Main();
const FsGameMenu::Screen& Settings();    // the player's name, the online agreement and the server
// The room that this player is in, and the way into it: going back from it leads to `from`.
const FsGameMenu::Screen& Lobby();
char32_t NameLetter(char32_t typed);    // for a Field with a player's name: the letter, or 0 if a name can't have it
void OpenLobby(const FsGameMenu::Screen& from);
} // namespace OnlineMenu
