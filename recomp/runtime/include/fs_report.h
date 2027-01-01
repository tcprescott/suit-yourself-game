// "Report a problem": puts the logs, the version and the facts about the computer into one text file, without private
// details, shows it, and sends it to server/inbox/ if the player says so. See recomp/docs/problem-reports.md.
#pragma once

#include "fs_menu.h"

namespace FsReport {

// Before anything is drawn. After a crash it offers a report: here, when that run never showed the game, and otherwise
// in the window as soon as the game runs. `quiet` is for runs without a player.
void AtStart(bool quiet);
// Once in each frame of the game: notes the names and codes in use, for the next report to leave out.
void EveryFrame();

void Open();
void DrawWindow();
constexpr const char* kWindowTitle = "Report a problem";
constexpr FsMenu::WindowSize kWindowSize{760, 600, 460, 420};

} // namespace FsReport
