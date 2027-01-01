// Into a match without the screens that choose it: from any screen of the menus, with players made from nothing.
// Everything here runs on the game's thread.
#pragma once

#include <array>
#include <cstdint>

struct CpuContext;

namespace FsMatchEntry {

struct Seat {
    bool used = false, person = false;    // otherwise the computer
    uint8_t character = 0;                // 0 to 25. The game never finishes loading when two players have the same.
    uint8_t color = 0;                    // 0 to 15
};

// The match settings (Game::GAMESELECT_INFO), or 0 while the game is starting.
uint32_t Settings();
// Puts four new players in the settings. The board and the rules stay: see FsMatchSetup for those.
void Fill(CpuContext* ctx, const std::array<Seat, 4>& seats);

// Leaves for the match with the settings as they are then, at the end of the current screen's next frame. The title
// screen and the menus are such screens; a match and the podium are not, and the request waits until they are over.
void Request();
void Cancel();

} // namespace FsMatchEntry
