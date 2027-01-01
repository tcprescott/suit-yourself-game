// "More records" in the results ledger: five pages worked out from the matches that were finished (fs_statistics.h), as a
// panel of our own over the game's menus. Everything here runs on the game's thread.
#pragma once

#include <cstdint>

#include "fs_game_menu.h"

namespace FsStatisticsPage {

// Takes the place of the game's own list of records (Game::RecordScene), with one button more.
const FsGameMenu::Screen& Records();

// Once in each frame, with the buttons held: `other` are those of no device in particular. While the pages are open they
// use them up, except for Back where that leaves them.
void TakeButtons(uint32_t& hold, uint32_t& other);

// Once in each frame of the window.
void Draw();
void BetweenFrames();    // for its font

} // namespace FsStatisticsPage
