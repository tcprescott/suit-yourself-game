// Prompts of ours at the bottom of the game's menus, made by the game itself: its box, its lettering, and the picture of
// the key or button. They can be clicked like its own. Call one in every frame in which it should show.
// See hle/fs_prompts.cpp.
#pragma once

#include <cstdint>
#include <string>

struct CpuContext;

namespace FsPrompts {
// One prompt to the right of "With friends", for the button that is Q on the keyboard.
void ShowThird(const std::string& text);
// "Previous page" and "Next page", on screens that turn pages with Q and E. "With friends" goes, as it takes the same
// button as "Next page".
void ShowPages();
// A text that was just put in the place on the right: it gets narrower letters if it is too long for it.
void FitThird(const std::string& text);

// Once in each frame of the game.
void EveryFrame(CpuContext* ctx);
// A text of ours by its message number, or nullptr when the number isn't ours.
const std::string* FindText(uint32_t message);
} // namespace FsPrompts
