// Screens and buttons of our own in the game's original menus: its layouts, buttons, sounds, title bar, help line and
// message window, with our texts. Keys and the mouse work on them as everywhere else. See hle/fs_game_menu.cpp; the
// screens that exist are in hle/fs_own_screens.cpp.
//
//     const Screen& Rooms() {
//         static const Screen screen{.title = [] { return Words("Play online"); },
//                                    .buttons = [] {
//             return std::vector<Button>{
//                 {Words("Make a room"), Words("Play with friends who type your code."), [] { Open(Lobby()); }},
//                 {Words("Test"), "", [] { Say(Words("It works.")); }}};
//         }, .parent = &OwnMenu()};
//         return screen;
//     }
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct CpuContext;

namespace FsGameMenu {

// ---- What a screen is ----

// Texts are UTF-8, "\n" starts a new line. They may come from other people: the game's own tags are taken out.
// What a screen with a panel shows beside the name of a setting, so that nobody has to click through the choices. Make
// buttons with one by Choice, Switch, Amount, Slider, Link, Info and Typed below.
struct Field;
struct Row {
    enum class Kind { None, Choices, Amount, Slider, Link, Text } kind = Kind::None;
    std::vector<std::string> texts;    // all the choices; for the other kinds the one text that is shown
    int at = 0;                        // the number of the choice that holds, or how full the slider is, in percent
    std::function<void(int)> pick;     // the same two, from a click
    bool lit = false;                  // a Text that is being typed
    Field* types = nullptr;            // what a Text that can be typed fills in
};

struct Button {
    std::string label;               // made narrower when it doesn't fit
    std::string help;                // the line at the bottom of the picture while the button is selected
    std::function<void()> chosen;    // may call one of the functions below; if it doesn't, the screen stays
    std::function<void(int)> change{};    // for a value: left is -1, right is 1, and 0 is the next one, round to the first
    Row row{};
};
constexpr size_t kMostButtons = 6;    // a longer list scrolls

// A line that the player types with the keyboard, or pastes with Ctrl+V: the first button of its screen, or the first row. Typing works
// whichever button is selected. It keeps its text until you change it.
struct Field {
    std::function<std::string()> label;      // comes before the text
    std::function<std::string()> help;
    size_t most = 12;                        // characters
    std::function<char32_t(char32_t)> take;  // the character to add for a typed one, or 0 for none. Without it, any
    std::function<void()> done;              // Enter or a click on the line
    std::string text;                        // in UTF-8
};

struct Screen {
    std::function<std::string()> title;
    std::function<std::vector<Button>()> buttons;    // any number; asked again after every choice, to show a new state
    const Screen* parent = nullptr;                  // where Back leads; without one, to the main menu
    std::function<void()> each;                      // every frame of the game while the screen is open
    std::function<void()> back;                      // instead of going to the parent
    uint32_t icon = 9, colour = 1;                   // of the title bar
    Field* field = nullptr;                          // static, as the screen
    float lower = 0;                                 // how far down the buttons are, to leave room for a drawing; the picture is 480 high
    // On a panel like the game's own options: the buttons with a row are lines of settings, up to kMostRows, and the
    // others are at its lower edge, up to kMostFeet. There are no pages.
    bool panel = false;
    size_t slots = 0;                                // rows to leave room for, so that others can come without moving the first
    size_t first = 0;                                // the button that is selected when it opens; on a panel, kMostRows is the first one below the rows
    float aside = 0;                                 // how much of the panel's left stays free for a drawing, of its 548
    // Tabs on top of the panel, for panels that belong together: each is a screen, whose title is the name of its tab.
    // They all have the same function here, and the same parent. The bar shows `heading` then.
    std::function<std::vector<const Screen*>()> tabs;
    std::function<std::string()> heading;
};
// Where a row is on a panel without tabs: how high above the middle of the picture, whose height is 480.
float RowHeight(size_t row, size_t rows, bool feet);
constexpr size_t kMostRows = 6, kMostFeet = 2, kMostTabs = 5, kMostChoices = 5;

// A setting with up to five choices, all of them to be seen.
Button Choice(std::string label, std::string help, std::vector<std::string> choices, int at, std::function<void(int)> pick);
Button Switch(std::string label, std::string help, bool on, std::function<void(bool)> set);
// A value between a minus and a plus. `change` gets -1 or 1. OK calls `chosen`, if there is one, for example to type it.
Button Amount(std::string label, std::string help, std::string value, std::function<void(int)> change, std::function<void()> chosen = {});
// 0 to 100 percent, in steps of ten.
Button Slider(std::string label, std::string help, int percent, std::function<void(int)> set);
// Something that has a screen of its own.
Button Link(std::string label, std::string help, std::string value, std::function<void()> chosen);

// Something to read. OK calls `chosen`, if there is one.
Button Info(std::string label, std::string help, std::string value, std::function<void()> chosen = {});
// A line to type in its place: OK or a click begins, and shows field.text. Enter, a click or going to another row ends
// with field.done, and Back leaves the text as it was. Otherwise `value` shows. Of the field, label and help aren't used.
Button Typed(std::string label, std::string help, std::string value, Field& field);

// ---- For `chosen`, `each`, `back` and the answers to a message ----

// Screens are kept by address, so they must live as long as the program: make them static.
void Open(const Screen& screen);
void Back();
void BackTo(const Screen& screen);    // for `back`, when a screen can be opened from more than one
// Goes to one of the game's own screens, such as kMainMenu. The numbers are Game::GameSequence::SEQUENCE_SCENE.
// kFreePlay is its first screen, how many people play. Don't go straight to a later one, such as the board list (7): they
// count the players that the earlier ones chose, and the way back from there puts Mario in the place of the player's Mii.
constexpr uint32_t kRules = 4, kOptions = 5, kMainMenu = 12, kCollection = 16, kFreePlay = 30;
void Leave(uint32_t scene, bool forward);
// Shows `text` in the game's message window, and then calls `then`.
void Say(std::string text, std::function<void()> then = {});
// The same with Yes and No.
void Ask(std::string text, std::function<void(bool yes)> then);
// Whether one of these is open or about to.
bool Speaks();
// For a screen that comes by itself. While one is set, the main menu goes to it as soon as it is open, by its button
// "Play Online". Call it in every frame; nullptr takes the wish back.
void OpenFromMainMenu(const Screen* screen);
uint32_t Buttons();    // what this presses there, for FS_KeyManagerUpdate
// Asks for the buttons again, for when something changed by itself.
void Refresh();

// ---- In a match ----

// "Other" in the turn menu can lead to screens too; they are then a list like that menu, without help lines. What is
// done there is no decision of the match: other computers and the match log don't hear of it. So it is only for a
// person at this computer.
constexpr int32_t kMatchRow = 0x101;          // what our line in "Other" answers
bool OpensInMatch(uint32_t progress);         // whether "Other" gets our line
// For fs_seats.cpp, which has the wrapper: runs our list instead of "Other". False when that is not open.
bool RunInMatch(CpuContext* ctx, uint32_t proc);
void ForgetMatch();                           // it ends, or its turn begins again

// The buttons held in this frame of the game, once for each.
void NoteButtons(uint32_t held);

// ---- The bar beside a list that scrolls ----

void NextFrame();    // once in each frame of the game
void DrawBar();      // with ImGui, over the game's picture
// Whether the mouse has the bar, so that nothing else takes it.
bool TakeBar(uint32_t ui);

// ---- Words ----

// The one in the game's language. Without a French or Spanish text, and in the other languages, the English one.
std::string Words(const char* english, const char* french = nullptr, const char* spanish = nullptr);
// A text of ours by its message number, or nullptr when the number isn't ours. For the game's text functions.
const std::string* FindText(uint32_t message);

// ---- For fs_mouse.cpp and fs_mod_rules.cpp ----

// The tabs, choices, minuses, pluses and sliders of the panel that is shown. `button` is a Game::BaseChildUI. The row of
// a tab is -1.
struct Part {
    uint32_t button = 0;
    int row = 0, number = 0;
    uint32_t bar = 0;    // of a slider: the nw4r::lyt::Pane that is as wide as all of it
};
std::vector<Part> PanelParts(uint32_t ui);
// The mouse is over this tab, or over none with -1. Call it in every frame. Nothing opens before a click.
void PointAtTab(CpuContext* ctx, uint32_t ui, int tab);
// A click on one. `along` is how far along the bar the mouse is, from 0 to 1.
void ClickPart(const Part& part, float along);

// The sixth round button of the main menu shares its place in the game's object with the fifth. This is the one that
// has no place at the moment.
uint32_t RoundButtonWithoutPlace(uint32_t topMenu);
void SelectRoundButtonWithoutPlace(CpuContext* ctx, uint32_t topMenu);
// Whether the game is on its way to a screen of ours, which it takes for its records screen.
bool OpensOwnScreen();

} // namespace FsGameMenu
