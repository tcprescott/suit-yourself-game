// A list with what the selected line says and does beside it, as a panel of our own over the game's menus: for lists that
// would be a long stack of big buttons, such as replays, credits and mods. A screen only says what is in it; this file's
// .cpp draws it and reads keys, controllers and the mouse. Everything here runs on the game's thread.
//
//     const FsGameMenu::Screen& Replays() {
//         static const FsListPanel::List list{.entries = [](int) { return std::vector<FsListPanel::Entry>{...}; }};
//         static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(list, {.title = ..., .parent = ...});
//         return screen;
//     }
//
// Don't call Say or Ask from such a screen: the panel is drawn over the game's message window. An action that can't be
// undone has `sure` instead, and what there is to say goes into the entry's texts.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fs_game_menu.h"

namespace FsListPanel {

// Texts are UTF-8 and may come from other people: they are only drawn, never put in the game's own texts. "\n" starts a new
// line in the `text` of a Text.
enum class Tone { Plain, Soft, Good, Bad };
struct Text {
    std::string heading;    // above it, or empty
    std::string text;
    Tone tone = Tone::Plain;    // of the heading, or of the text when there is none
};
struct Action {
    std::string label;
    std::function<void()> run;
    std::string sure{};    // when set: the button asks this first, and runs when it is pressed again
    bool half = false;     // half as wide, two beside each other, for many short ones
};
enum class Switch { None, Off, On, Broken };
struct Entry {
    std::string key;     // what stays the same while the list changes
    std::string name;
    std::string mark{};    // small, at the right end of the line
    Switch state = Switch::None;    // a switch there instead
    std::string title{};    // on the right side; without one, the name
    std::string under{};    // a small line below that
    std::vector<Text> texts{};
    std::vector<Action> actions{};    // the first is what OK or a click on the line does when it is the only one, or has a switch
};
struct List {
    std::function<std::vector<std::string>()> tabs{};    // up to five, or none
    std::function<std::vector<Entry>(int tab)> entries;    // asked in every frame: don't read files here without keeping the answer
    std::function<std::vector<Action>()> below{};    // up to two buttons under the list
    std::function<std::string()> help{};             // the game's help line
    std::function<bool(int tab)> longTexts{};        // a narrower list, for short names with much to read beside them
    std::function<bool()> busy{};                    // while it waits for something else, it takes no buttons or clicks
    std::function<std::string(int tab)> empty{};     // instead of the list when there is nothing
};

// `like` has the title, parent, icon, each and back. `list` has to be static.
FsGameMenu::Screen MakeScreen(const List& list, FsGameMenu::Screen like);
// Which entry is selected when the list opens next, such as one that was just made. Otherwise it is where the player left it.
void SelectNext(const List& list, std::string key, int tab = 0);
// The key of the selected entry, for what is `below`; and the tab.
std::string Selected();
int Tab();

// Once in each frame, with the buttons held: `other` are those of no device in particular. While a panel is open it
// uses them all up except Back.
void TakeButtons(uint32_t& hold, uint32_t& other);
// Once in each frame of the window.
void Draw();
void BetweenFrames();    // for its font

} // namespace FsListPanel
