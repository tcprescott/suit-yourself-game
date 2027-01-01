// "With friends": everyone takes one of four places on one screen, with a phone, a game controller or the keyboard.
// The computer plays the empty places. See recomp/docs/party-mode.md. Everything here runs on the game thread.
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace FsGameMenu { struct Screen; }

namespace FsPartyJoin {

// The game goes from one of its scenes to the next. The screen that comes instead, or nullptr.
const FsGameMenu::Screen* Instead(uint32_t scene);
// Whether the screen is open. It reads its buttons itself then.
bool IsOpen();
bool WithFriends();    // the game is, or was last, with friends and not alone
// How much of the panel's left side the code has, and whether there are buttons at its lower edge.
constexpr float kAside = 192;
bool HasFeet();
// Once in each frame, with all buttons of the keyboard, mouse and game controllers, and `other`, those that belong to
// no device in particular, such as a click on a button prompt. Returns what is left for the game.
uint32_t EveryFrame(uint32_t all, uint32_t other);

// Whether each place has a controller of its own; otherwise everyone shares the first one.
bool OneEach();
// The buttons for controller 0 to 3. Once for each in a frame, after EveryFrame.
uint32_t Buttons(int controller);

// Whether the keyboard or a game controller has the place, so that a phone can't take it.
bool Holds(int place);
// The same, also when a phone can take it. All false when nobody came by the screen.
std::array<bool, 4> Here();
// Gives the place to the next phone that wants it.
void Free(int place);
// Whether the menus are on the way to a match from that screen, or have it open.
bool OnTheWay();
// The match begins with these places; from the form on a phone, which starts it from anywhere in the menus.
void SettleForPhones();

enum class By { Nobody, Keyboard, Pad, Phone };
struct Place {
    By by = By::Nobody;
    bool away = false;
    std::string name;
    int phones = 0;    // a team has more than one
};
std::array<Place, 4> Places();

} // namespace FsPartyJoin
