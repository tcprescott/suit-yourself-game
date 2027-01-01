#pragma once

// The menu bar. fs_menu_items.cpp says what is in it, once for every system: fs_menu.cpp draws it over the
// game's window like a Windows menu, and fs_menu_mac.mm puts the same items in the menu bar of macOS.

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct ImFont;
struct ImFontAtlas;

namespace FsMenu {

struct Item {
    enum class Mark { None, Check, Bullet };

    std::string label;    // "&" before the letter that chooses it; empty for a separator
    std::string shortcut; // shown only; whoever handles the key does the work
    std::function<void()> run;
    std::vector<Item> items; // a submenu, or one of the menus in the bar
    Mark mark = Mark::None;
    bool enabled = true;

    bool separator() const { return label.empty(); }
};

// Something that is done at once.
Item Command(std::string label, std::function<void()> run, std::string shortcut = {});
// A setting that is on or off.
Item Toggle(std::string label, bool on, std::function<void()> run, std::string shortcut = {});
// One choice out of several.
Item Choice(std::string label, bool chosen, std::function<void()> run);
Item Submenu(std::string label, std::vector<Item> items);
Item Separator();
// The size inside a window when it opens, at 96 dots per inch. The player can change it, and the page fills the window.
// Without one the window is as big as its page, and stays so: for pages that don't look at the size of their window.
struct WindowSize {
    int width = 0, height = 0;
    int minWidth = 0, minHeight = 0;
};
// Opens a window with this title, whose contents `draw` makes with ImGui.
Item Window(std::string label, std::string title, std::function<void()> draw, WindowSize size = {});

// What is in the bar, from left to right. Made anew whenever it is shown, so marks are always right.
std::vector<Item> Bar();
void OpenOptions();
void OpenAbout();
// Shows a folder in the system's file manager.
void OpenFolder(const std::filesystem::path& folder);

// Each title has a window of its own beside the game's. If that can't be made, it opens over the game, one at a time.
void OpenWindow(std::string title, std::function<void()> draw, WindowSize size = {});
// Closes the window that is being drawn.
void CloseWindow();
// For those that draw one: whether its page asked for that.
bool TakeCloseRequest();
// Makes the windows outside the game's; fs_menu_window.cpp does. Returns false if it can't.
using WindowMaker = bool (*)(const std::string& title, const std::function<void()>& draw, const WindowSize& size);
void SetWindowMaker(WindowMaker maker);
// Gives the menu's windows windows of their own from now on (fs_menu_window.cpp).
void UseOwnWindows();
// The page of a window with ImGui: fills the ImGui window that is open, and returns its size with the margins.
struct PageSize { float width, height; };
PageSize DrawPage(const std::function<void()>& draw, float maxWidth, float maxHeight);
// The same for a page that fills this much room.
void DrawFilledPage(const std::function<void()>& draw, float width, float height);

// When the bar is there while nobody uses it.
enum class BarMode {
    OnDemand, // only after F10
    Always,   // in a window
    AtEdge,   // in full screen: while the mouse is at the top of the screen
};
// Each frame, before Draw. fs_menu_place.cpp does it for the game.
void SetBarMode(BarMode mode, float scale);
float BarHeight(float scale);
// Whether the bar is in sight.
bool BarVisible();
// Whether the mouse is on a bar in sight, so that a click there is not for the game.
bool MouseOnBar();
// Shows the bar of the game's window where it belongs, and makes room for it above the picture.
void PlaceBar(float scale);
// How much taller the game's window became to have the bar. It is saved without that.
unsigned WindowGrowth();
// The menus are in a menu bar of the system, so the window needs none.
void UseSystemBar();
bool HasSystemBar();

// True while the menu, or a window over the game, is in use; the game gets no input then.
bool Active();
// True while the bar in the window is in use: a menu is open, or F10 was pressed.
bool BarShown();
void ToggleBar();
void CloseBar();

enum class Key { Left, Right, Up, Down, Enter, Escape };
// Both return whether the menu used the key.
bool HandleKey(Key key);
bool HandleLetter(char letter);

// Between two ImGui frames: loads the font for the current ImGui context, sized for `scale` (1 is 96 dots per inch) times `pixels` per ImGui unit.
void BetweenFrames(float scale, float pixels);
// The font of the menu bar in another size, with the letters of European languages. Only between frames.
ImFont* AddFont(ImFontAtlas& atlas, float pixels, const char* name);
// Within a frame. Returns the height of the bar, 0 when it is out of sight.
float Draw(float scale);
// The font and colours of a Windows dialog, for windows drawn between the two calls.
void PushStyle(float scale);
void PopStyle();
// The same font and size, for the lines that are shown over the game. They keep their white on black.
void PushOverGame(float scale);
void PopOverGame();

// Runs a chosen item between frames' work, on the thread that draws.
void RunLater(std::function<void()> run);
// The label without its "&".
std::string PlainLabel(const std::string& label);

#if defined(__APPLE__)
void InstallNativeBar(); // once the window exists
#endif

} // namespace FsMenu
