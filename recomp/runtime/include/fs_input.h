// Keyboard, mouse and game controllers for Fortune Street: which key means which Wii Remote button, and what the mouse is
// doing. It knows nothing about the game's memory; hle/fortune_street.cpp hands the buttons to the game
// and hle/fs_mouse.cpp works out what the pointer is over. Everything here runs on the game thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

union SDL_Event;

namespace FsInput {

// WPAD buttons that more than one file needs.
constexpr uint32_t kOne = 0x0200, kTwo = 0x0100, kA = 0x0800, kB = 0x0400, kMinus = 0x1000, kPlus = 0x0010;
constexpr uint32_t kPhoneCode = 0x20000;    // made up, for a key that isn't the game's: see TakePhoneCode

// blocked: the menu bar or a question is open. True when the event was the new key for the key list.
// elsewhere: the event is for another window than the game's.
bool HandleEvent(const SDL_Event& event, bool blocked, bool elsewhere = false);

// Calls `then` at the next press of a key or button that the game knows, even while the game gets no input. When it
// returns true, the press was for it and goes nowhere else. It is asked only once.
void AtNextPress(std::function<bool()> then);

// The Wii Remote buttons held this game frame. Call exactly once per frame: a tap that is shorter than a
// frame still shows up in one.
uint32_t TakeButtons();
// The parts of what TakeButtons returned last: the keyboard with the mouse, and each game controller, by SDL's number
// for it. A controller is known from the first time it is touched until it is unplugged.
uint32_t OwnButtons();
uint32_t PadButtons(uint32_t pad);
std::vector<uint32_t> Pads();
// Whether the key that shows and hides the code for phones was pressed since the last call.
bool TakePhoneCode();
uint32_t LastPad();    // the one used last, or 0

// The mouse, for the screens that understand it. x and y run from -1 to 1 across the game's picture, y down.
struct Pointer {
    float x = 0.0f;
    float y = 0.0f;
    bool inside = false;    // over the game's picture
    bool active = false;    // it moved or was clicked this frame, so it may change what is selected
    bool rested = false;    // it stopped on something, or was clicked, and is not just passing over
};
Pointer GetPointer();

// What a screen says the pointer is over. A click presses A only once the screen has answered, so the
// thing under the pointer is selected first.
enum class Over {
    Unknown,    // the screen has nothing to point at, so a click is simply A
    Nothing,    // beside everything that can be picked: a click does nothing
    Selected,   // over something, and it is selected: a click is A
    Selecting,  // over something that is about to be selected: wait a frame
};
void SetOver(Over over);

// For screens that act on a click themselves. True once per click.
bool TakeClick();
// Whether the button of the click that was taken last is still down, for dragging.
bool ClickStillDown();
// For screens where turning the wheel should press a button: one press for each step. Call it every frame.
void WheelPresses(uint32_t up, uint32_t down);
// For screens that scroll by themselves: the steps of the wheel in this frame, up is more. Instead of the above.
int TakeWheel();
// Presses a button once, for screens where the mouse has to move the selection one step at a time. Call it
// every frame with what is selected now, until that is right: it waits for each press to change something.
void Tap(uint32_t button, int selected);
// The oldest number key not used yet, or -1.
int TakeDigit();
// For screens where the player types a text. Call it every frame with what has been typed meanwhile as its answer, in
// UTF-8 with "\b" for Backspace; keys that write something then don't press buttons, and Ctrl+V pastes. The space bar
// still does, unless `space` is set. It ends by itself when it isn't called any more.
std::string TakeText(bool space);
// Puts a text on the clipboard, such as a code to send to friends.
void CopyText(const std::string& text);
// Counts the frames, for code that can run more than once in one.
uint32_t Frame();

// Whether the bottom of the screen offers "With friends", "Play alone" or "Back to title screen". They want 1 and
// B together on a remote; here they have a key of their own, which stands in for 1 meanwhile.
void SetFriendsShown(bool shown);

// ---- For the button pictures; see fs_icons.cpp ----
// What the player used last. A Wii Remote and the buttons of a test script report with Used.
enum class Device { Keyboard, Mouse, Pad, Remote };
Device LastDevice();
void Used(Device device);
// What to press for a Wii Remote button on the device in use, or on the keyboard or mouse if that has nothing for it.
struct Hint {
    int mouse = 0;           // a mouse button as SDL counts them, or 0 for a key
    std::string key;         // the key's name on the player's keyboard layout; empty if nothing is set
    std::string usKey;       // its name on a US keyboard
    std::string pad;         // what a controller's button says: "A", "LB", "Start", "Cross"; empty if it is none
};
Hint HintFor(uint32_t button);
// Goes up when the keys change.
uint32_t KeysVersion();

// The key list in the menu bar (F10).
void DrawSettings();

// The same list for a screen of the game (fs_own_settings.cpp). Actions count from 0.
int ActionCount();
std::string ActionName(int action);                 // as Config.toml calls it
std::vector<std::string> KeysOf(int action);
void RemoveKey(int action, int key);                // a place in KeysOf
void UseDefaultKeys();
// The next key or button that is pressed becomes the action's; Delete and waiting ten seconds change nothing. Call
// Capturing in every frame: once it is false, that is over.
void Capture(int action);
bool Capturing();

} // namespace FsInput
