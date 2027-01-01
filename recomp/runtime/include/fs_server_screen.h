// "Server" in Play Online: ours, this computer for the home network, or somebody else's.
#pragma once

#include <string>

#include "fs_game_menu.h"

namespace FsServerScreen {

std::string Name();    // of the server in use
std::string Help();
const FsGameMenu::Screen& Choice();

} // namespace FsServerScreen
