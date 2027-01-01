// "Find a board": the boards of the community site in one list to search, as a panel of our own over the game's menus.
// It is a screen under Suit Yourself > Boards, and opens over the game's own list of boards before a match, where it
// has the boards of that list too. Everything here runs on the game's thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace FsBoardBrowser {

// Opens the screen. `mine`: with the downloaded boards only, until the player chooses otherwise.
void Open(bool mine);

// ---- For the game's own list (custom_boards.cpp) ----
struct Listed {
    uint32_t map;    // its number in the game
    std::string name;
};
// In every frame in which a board can be chosen there. It offers "Find a board" below the list. `boards` gives what is in the
// list; `easy` says for which rules. Returns the number of the board that the player chose in the browser, or 0.
uint32_t AtGameList(bool easy, const std::function<std::vector<Listed>()>& boards);
void OpenOverGameList();
// Whether the browser is over the game's list, so that the mouse is not for what is below.
bool CoversGameList();

// Once in each frame, with the buttons held: `other` are those of no device in particular. While the browser is open it
// uses them up, except for Back where that leaves the screen.
void TakeButtons(uint32_t& hold, uint32_t& other);

// Once in each frame of the window.
void Draw();
void BetweenFrames();    // for its font

} // namespace FsBoardBrowser
