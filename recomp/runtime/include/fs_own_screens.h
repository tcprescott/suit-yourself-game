// The screens of our own in the game's menus; see hle/fs_own_screens.cpp.
#pragma once

#include "fs_game_menu.h"

namespace FsOwnScreens {
// What the sixth round button of the main menu opens.
const FsGameMenu::Screen& OwnMenu();
std::string OwnMenuHelp();
// What "Play Online" opens, in the place of the main menu's "Nintendo WFC". While there is none, the original stays.
const FsGameMenu::Screen* PlayOnline();
// What the main menu's "Options" opens: the game's own options and ours. fs_own_settings.cpp has these.
const FsGameMenu::Screen& Options();
const FsGameMenu::Screen& Speed();
const FsGameMenu::Screen& Picture();
// Boards, texture packs, mods and replays. fs_own_library.cpp, fs_own_packs.cpp and fs_own_replays.cpp have these.
const FsGameMenu::Screen& Boards();
const FsGameMenu::Screen& TexturePacks();
const FsGameMenu::Screen& Mods();
const FsGameMenu::Screen& Replays();
// The player's own Miis. fs_own_miis.cpp has this.
const FsGameMenu::Screen& Miis();
// Asks whether to open the page to download a newer version from; `text` says why. `then` comes after that.
// fs_own_updates.cpp has this.
void OfferUpdate(const std::string& text, std::function<void()> then = {});
// The version and updates, reporting a problem, the credits and the license. fs_own_about.cpp has this.
const FsGameMenu::Screen& About();
// What "Suit Yourself" under "Other" in a match opens.
const FsGameMenu::Screen& InMatch();
} // namespace FsOwnScreens
