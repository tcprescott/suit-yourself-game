// Community boards and texture packs, downloaded from inside of the game. libs/community does the work.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "community/boards.h"
#include "community/packs.h"
#include "community/worker.h"
#include "fs_menu.h"

namespace FsDownloads {

// Between two pictures. Shows the texture pack that the player chose, or that just arrived.
void BetweenFrames();

// For the game's own screens: opens the window for boards. As long as it is in front, a controller works there and not
// in the game.
void OpenBoards();
// Goes up when a downloaded board has been put in place or removed, also after the window was closed.
// CustomBoards::Rescan() has been called by then.
unsigned BoardsVersion();
// Whether the game has to go without its controller for that. Asked in every frame.
bool TakesInput();

// For the screens in the game's menus (fs_own_library.cpp).
community::Boards& CommunityBoards();
community::Packs& TexturePacks();
std::string CurrentPack();                  // its id, or nothing for the game's own pictures
void UsePack(const std::string& id);

// What Download says when the address doesn't exist.
inline constexpr const char* kNotThere = "The site doesn't have this file any more.";
// Downloads an https address to `target`, which no other thread may use; see community::Fetch. Not for the game thread.
std::string Download(const std::string& url, const std::filesystem::path& target, std::uint64_t limit, community::Progress& progress);

// Windows of the menu bar.
inline constexpr FsMenu::WindowSize kBoardsSize{1100, 760, 640, 420}, kTexturesSize{800, 500, 480, 320};
void DrawBoards();
void DrawTextures();

// The system's program for requests to a website.
std::string CurlProgram();

} // namespace FsDownloads
