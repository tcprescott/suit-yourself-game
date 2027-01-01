// "Find a room": the public list of rooms, with filters, as a panel of our own over the game's menu. What a host puts in
// the list is in fs_online_listing.h. Everything here runs on the game's thread.
#pragma once

#include <cstdint>

#include "fs_game_menu.h"

namespace FsRoomBrowser {

const FsGameMenu::Screen& Screen();

// Once in each frame, with the buttons held: `other` are those of no device in particular. While the panel is open it
// uses them all up except Back.
void TakeButtons(uint32_t& hold, uint32_t& other);

// Once in each frame of the window.
void Draw();
void BetweenFrames();    // for its font

} // namespace FsRoomBrowser
