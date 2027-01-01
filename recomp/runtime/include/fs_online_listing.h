// The host's side of the public list of rooms: the screens to make or change a room, what strangers read about it, and
// the players in it. The list itself is in fs_room_browser.h. Everything here runs on the game's thread.
#pragma once

#include <string>

#include "fs_game_menu.h"

namespace OnlineListing {

// To make a room, or to change the one this player hosts. A new one is private until the player says otherwise.
const FsGameMenu::Screen& Form();
void StartForm();    // before opening it for a new room

// For the host's room: whether it is in the list, or why not, in words.
std::string Status();
// Tells the host once when the list refuses the room. Call it every frame while the room is on screen.
void ShowRefusal();

// Who is in the room. The host can choose somebody and remove them.
const FsGameMenu::Screen& Players();

std::string TimeLimit();             // "2 min"
FsGameMenu::Button WhoMayWatch();    // a row for a panel

} // namespace OnlineListing
