// Ready-made phrases that the players of an online room send each other; see docs/quick-chat.md. Only the phrase's number
// travels, and everybody reads it in their own language. Everything here runs on the game's thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "fs_game_menu.h"

union SDL_Event;

namespace QuickChat {

std::vector<std::string> Phrases();

// Whether there is a room to say something in.
bool Ready();
// Opens or closes the list of phrases. The key T does the same.
void Toggle();
// False when this player has said too much at once.
bool Say(std::size_t phrase);

// Called by OnlineRoom. False when the number is none of ours, which no honest game sends.
bool Received(uint8_t player, uint8_t phrase);
// The next player with this number is somebody else.
void PlayerLeft(uint8_t player);
// The room is gone, and who was muted with it.
void Forget();

// Called by FsInput with everything that happens to the keyboard. `letters`: T has another use at the moment. True when
// it was for the list; it then goes nowhere else.
bool HandleEvent(const SDL_Event& event, bool letters);
// Whether the mouse is on the open list, so that a click is not for the game.
bool HasMouse();

// Within the frame of the overlay: what was said, and the list when it is open.
void Draw();

// For the screens in the game's own style, which work without a keyboard or mouse: the phrases, and muting players.
std::string ScreenTitle();
std::vector<FsGameMenu::Button> ScreenButtons();

} // namespace QuickChat
