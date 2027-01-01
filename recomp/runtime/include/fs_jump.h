// The test menu: straight to a match on any board, an arcade game, a square, a venture card or a moment that was saved
// earlier. The window (Tools > Test menu) and scripts (FS_TEST_JUMP) use the same commands, which
// recomp/docs/test-menu.md lists. Everything here runs on the game's thread.
#pragma once

#include <cstdint>
#include <string>

#include "fs_menu.h"

struct CpuContext;

namespace FsJump {

// Goes somewhere as soon as the game can, which may take a few frames or until a player's next turn. Returns what is
// wrong with the command, or nothing. A new command takes the place of one that still waits.
std::string Go(const std::string& command);
void Cancel();

struct Status {
    enum class State { Idle, Waiting, Done, Failed } state = State::Idle;
    std::string text;    // what it waits for, or why it failed
};
const Status& Now();

constexpr FsMenu::WindowSize kWindowSize{520, 460, 420, 240};
void DrawWindow();

// ---- For the wrappers ----
void EveryFrame();                                          // in the menus too
uint32_t Buttons();                                         // that it presses itself, for the screens on the way
void BeforeFrame(CpuContext* ctx, uint32_t progress);       // a frame of a match
int Rolled(uint32_t progress, int number);                  // a roll that counts; gives the number to use
void MatchEnding();

// Ends the match and goes to the title screen, or to the main menu for somebody who came from there. False while that
// isn't possible: before the first turn and during an arcade game.
bool LeaveMatch(CpuContext* ctx, uint32_t progress, bool toMainMenu = false);

} // namespace FsJump
