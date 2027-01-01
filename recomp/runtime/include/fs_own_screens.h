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
// Boards, texture packs, mods and replays. fs_own_library.cpp has these.
const FsGameMenu::Screen& Boards();
const FsGameMenu::Screen& TexturePacks();
const FsGameMenu::Screen& Mods();
const FsGameMenu::Screen& Replays();
// The player's own Miis. fs_own_miis.cpp has this.
const FsGameMenu::Screen& Miis();
// Whether a newer version is out, and the button that leads there. fs_own_updates.cpp has these.
const FsGameMenu::Screen& Updates();
FsGameMenu::Button UpdatesButton(const FsGameMenu::Screen& from);    // Back leads to `from`
// Asks whether to open the page to download it from; `text` says why. `then` comes after that.
void OfferUpdate(const std::string& text, std::function<void()> then = {});
// The version, the credits and the license. fs_own_about.cpp has this.
const FsGameMenu::Screen& About();
// What "Suit Yourself" under "Other" in a match opens.
const FsGameMenu::Screen& InMatch();
} // namespace FsOwnScreens
