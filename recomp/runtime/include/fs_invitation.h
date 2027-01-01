// Links that lead to a room for online play. A link starts the setup program, which leaves it in the player's folder
// for the game, whether that is running already or about to start; on a Mac the running game gets it from the system.
// Nothing is joined before the player says so. See recomp/docs/invitations.md.
#pragma once

#include <string>

union SDL_Event;
namespace FsGameMenu { struct Screen; }

namespace FsInvitation {

// A link from anywhere. The player is asked as soon as they are in the menus. Any thread may call this, at any time.
void Take(const std::string& link);

// The link for friends to a room with this code, or nothing if a link can't lead there: it only knows our own server.
std::string LinkTo(const std::string& code);

// ---- where the game comes by ----
void HandleEvent(const SDL_Event& event);
void BetweenFrames();                                // on the window's thread
void Draw();                                         // a line that says an invitation waits
void EveryFrame();                                   // on the game's thread, like the next one
void OnScreen(const FsGameMenu::Screen& shown);      // one of our own screens is open and has nothing to say

} // namespace FsInvitation
