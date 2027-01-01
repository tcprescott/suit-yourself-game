// What fs_game_menu.cpp and fs_game_menu_match.cpp share.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fs_game_menu.h"

namespace FsGameMenu::parts {

struct Destination {
    const Screen* screen = nullptr;    // or one of the game's:
    uint32_t scene = kMainMenu;
    bool forward = false;
};
struct Message {
    bool question = false;
    std::string text;
    std::function<void(bool)> then;
};

// Set by Open, Back, Leave, Say, Ask and Refresh.
extern std::optional<Destination> g_going;
extern std::optional<Message> g_toShow;
extern bool g_refresh;
extern const Screen* g_shown;
extern Field* g_typing;    // of a row that was made by Typed

// Buttons newly pressed in this frame, or held long enough to repeat.
constexpr uint32_t kUp = 8, kDown = 4, kLeft = 1, kRight = 2, kOk = 0x800, kCancel = 0x400, kNext = 0x200, kPrevious = 0x100;
uint32_t Pressed();

// ---- lists that are longer than what fits (fs_game_menu_scroll.cpp) ----

// Where the bar is, in 480ths of the picture's height: x from its middle, the others from its top.
struct ScrollPlace { float x = 0, top = 0, bottom = 0; };
// The first line that shows after scrolling `by` lines, of a list of `all` lines of which `fit` show.
size_t Scrolled(size_t first, int by, size_t fit, size_t all);
// Call it in every frame in which the list can be used.
void ShowBar(const ScrollPlace& place, size_t first, size_t fit, size_t all);
// At once, for a message: the bar is drawn over the game's picture, so it would be on top.
void HideBar();
// The first line that shows, while the mouse drags the bar.
std::optional<size_t> DragBar();

// ---- the panel (fs_game_menu_panel.cpp), for a screen that has one ----

struct PanelNames { uint32_t scene, row, foot, anchor; };    // in the game's memory: three layouts and a pane
PanelNames GetPanelNames(CpuContext* ctx);
// The list as the panel has it: kMostRows rows and then kMostFeet others. The ones that aren't used have no label.
std::vector<Button> PanelList(std::vector<Button> list);
// Adds the tabs and what is beside the names, for as many as there can be.
void MakePanel(CpuContext* ctx, uint32_t ui);
// Puts everything in its place, writes the texts and lights what holds.
void ShowPanel(CpuContext* ctx, uint32_t ui, const std::vector<Button>& list);
// Goes to the tab before or after, or to the one that was clicked. Null when there is nothing to change.
const Screen* OtherTab(int step);
const Screen* TakeClickedTab();
void ForgetPanel();
// What a line that is being typed looks like.
std::string WithCursor(const Field& field);

} // namespace FsGameMenu::parts
