// Draws the menu bar and its windows. The measures and colours are those of a program's menu in Windows at
// 96 dots per inch. Nothing here knows the game; see fs_menu_items.cpp for what is in the menus.
#include "fs_menu.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <utility>

#include "../boardeditor/src/font_inter.h"

namespace FsMenu {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

using Clock = std::chrono::steady_clock;

constexpr ImU32 kBarBack = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kBarHover = IM_COL32(229, 243, 255, 255);
constexpr ImU32 kBarOpen = IM_COL32(204, 232, 255, 255);
constexpr ImU32 kBarBorder = IM_COL32(153, 209, 255, 255);
constexpr ImU32 kBack = IM_COL32(242, 242, 242, 255);
constexpr ImU32 kBorder = IM_COL32(204, 204, 204, 255);
constexpr ImU32 kHover = IM_COL32(145, 201, 247, 255);
constexpr ImU32 kHoverDisabled = IM_COL32(230, 230, 230, 255);
constexpr ImU32 kMarkBack = IM_COL32(144, 200, 246, 255);
constexpr ImU32 kMarkBackHover = IM_COL32(86, 176, 250, 255);
constexpr ImU32 kLine = IM_COL32(215, 215, 215, 255);
constexpr ImU32 kText = IM_COL32(0, 0, 0, 255);
constexpr ImU32 kTextDisabled = IM_COL32(109, 109, 109, 255);

constexpr float kFontSize = 16.0f; // line height of 9 point Segoe UI
constexpr float kBarHeight = 20.0f;
constexpr float kTitlePad = 7.0f;
constexpr float kItemHeight = 22.0f;
constexpr float kSeparatorHeight = 7.0f;
constexpr float kGutter = 32.0f; // room for the mark
constexpr float kRightPad = 20.0f;
constexpr float kShortcutGap = 28.0f;
constexpr float kFrame = 3.0f; // around the items
constexpr auto kSubmenuDelay = std::chrono::milliseconds(250);
constexpr const char* kFontName = "FsMenu";

struct Level {
    int selected = -1; // within the menu that is open at this depth
};

BarMode g_mode = BarMode::OnDemand;
bool g_revealed = false; // in sight because of the mode
bool g_mouseOnBar = false;
bool g_systemBar = false;
bool g_shown = false; // in use
int g_title = 0;             // the highlighted menu in the bar, -1 for none
std::vector<Level> g_levels; // the menus that are open, from the bar outwards
bool g_openedByPress = false; // the button that opened the menu is still down
ImVec2 g_mouse{-1.0f, -1.0f};
int g_waitLevel = -1, g_waitItem = -1; // a submenu opens or closes when the mouse has rested on an item
Clock::time_point g_waitSince;

std::string g_windowTitle;
std::function<void()> g_windowDraw;
int g_windowNew = 0; // frames until a newly opened window has its size

std::vector<std::function<void()>> g_later;

WindowMaker g_maker = nullptr;
WindowSize g_windowSize; // of the window that is open over the game
bool g_closeWindow = false; // the page that is being drawn wants its window to close

ImGuiStyle g_savedStyle;
bool g_fontPushed = false;
float g_savedFontScale = 1.0f;

// Every ImGui context has fonts of its own.
ImFont* Font() {
    for (ImFont* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), kFontName) == 0) return font;
    return nullptr;
}

void PushMenuFont() {
    ImFont* const font = Font();
    g_fontPushed = font != nullptr && font->IsLoaded();
    if (g_fontPushed) ImGui::PushFont(font);
}

std::filesystem::path SystemFont() {
    std::vector<std::filesystem::path> places;
#if defined(_WIN32)
    const char* windows = std::getenv("WINDIR");
    places.push_back(std::filesystem::path(windows != nullptr ? windows : "C:\\Windows") / "Fonts" / "segoeui.ttf");
#elif defined(__APPLE__)
    places = {"/System/Library/Fonts/SFNS.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf"};
#else
    places = {"/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf", "/usr/share/fonts/noto/NotoSans-Regular.ttf",
              "/usr/share/fonts/google-noto/NotoSans-Regular.ttf", "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
              "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
              "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"};
#endif
    std::error_code ignored;
    for (const auto& place : places)
        if (std::filesystem::is_regular_file(place, ignored)) return place;
    return {};
}

const Item* MenuAt(const std::vector<Item>& bar, size_t level) {
    if (g_title < 0 || g_title >= static_cast<int>(bar.size())) return nullptr;
    const Item* menu = &bar[static_cast<size_t>(g_title)];
    for (size_t i = 0; i < level; ++i) {
        const int at = g_levels[i].selected;
        if (at < 0 || at >= static_cast<int>(menu->items.size())) return nullptr;
        menu = &menu->items[static_cast<size_t>(at)];
    }
    return menu;
}

int Next(const Item& menu, int from, int step) {
    const int count = static_cast<int>(menu.items.size());
    if (from < 0 && step < 0) from = 0;
    for (int i = 0; i < count; ++i) {
        from = (from + step + count) % count;
        if (!menu.items[static_cast<size_t>(from)].separator()) return from;
    }
    return -1;
}

void OpenMenu(const std::vector<Item>& bar, int title, bool keyboard) {
    g_title = title;
    g_levels.assign(1, {});
    g_waitLevel = -1;
    if (keyboard) g_levels[0].selected = Next(bar[static_cast<size_t>(title)], -1, 1);
}

// Opens the submenu or does what the item is for.
void Choose(const Item& item, bool keyboard) {
    if (!item.enabled || item.separator()) return;
    g_waitLevel = -1;
    if (!item.items.empty()) {
        g_levels.push_back({keyboard ? Next(item, -1, 1) : -1});
        return;
    }
    if (item.run) RunLater(item.run);
    CloseBar();
}

char AccessKey(const std::string& label) {
    const size_t at = label.find('&');
    return at + 1 < label.size() && at != std::string::npos
               ? static_cast<char>(std::tolower(static_cast<unsigned char>(label[at + 1]))) : '\0';
}

float TextWidth(const std::string& text) { return ImGui::CalcTextSize(text.c_str()).x; }

void DrawLabel(ImDrawList* list, ImVec2 at, ImU32 color, const std::string& label, float scale) {
    const std::string plain = PlainLabel(label);
    list->AddText(at, color, plain.c_str());
    const size_t mark = label.find('&');
    if (mark == std::string::npos || mark + 1 >= label.size()) return;
    const float x0 = at.x + TextWidth(plain.substr(0, mark));
    const float x1 = at.x + TextWidth(plain.substr(0, mark + 1));
    const float y = std::round(at.y + ImGui::GetFontSize() - 2.0f * scale);
    list->AddRectFilled({std::round(x0), y}, {std::round(x1), y + std::max(1.0f, std::floor(scale))}, color);
}

struct Box {
    ImVec2 min, max;
    bool has(ImVec2 p) const { return p.x >= min.x && p.x < max.x && p.y >= min.y && p.y < max.y; }
};

struct Popup {
    Box box;
    std::vector<Box> items;
};

Popup Measure(const Item& menu, ImVec2 at, ImVec2 other, float scale, ImVec2 screen) {
    float label = 0.0f, shortcut = 0.0f, height = 0.0f;
    for (const Item& item : menu.items) {
        label = std::max(label, TextWidth(PlainLabel(item.label)));
        shortcut = std::max(shortcut, TextWidth(item.shortcut));
        height += (item.separator() ? kSeparatorHeight : kItemHeight) * scale;
    }
    float width = (kGutter + kRightPad) * scale + label;
    if (shortcut > 0.0f) width += kShortcutGap * scale + shortcut;
    const float frame = kFrame * scale;
    const ImVec2 size{std::ceil(width + frame * 2.0f), std::ceil(height + frame * 2.0f)};
    // `other` is where the menu's right edge goes if there is no room to the right.
    if (at.x + size.x > screen.x) at.x = std::max(0.0f, other.x - size.x);
    if (at.y + size.y > screen.y) at.y = std::max(0.0f, screen.y - size.y);
    Popup popup{{at, {at.x + size.x, at.y + size.y}}, {}};
    float y = at.y + frame;
    for (const Item& item : menu.items) {
        const float next = y + (item.separator() ? kSeparatorHeight : kItemHeight) * scale;
        popup.items.push_back({{at.x + frame, y}, {at.x + size.x - frame, next}});
        y = next;
    }
    return popup;
}

void DrawPopup(ImDrawList* list, const Item& menu, const Popup& popup, int selected, float scale) {
    const Box& box = popup.box;
    for (int i = 4; i > 0; --i) {
        const float d = static_cast<float>(i) * scale;
        list->AddRectFilled({box.min.x + 4.0f * scale, box.min.y + 4.0f * scale}, {box.max.x + d, box.max.y + d},
                            IM_COL32(0, 0, 0, 20));
    }
    const float line = std::max(1.0f, std::floor(scale));
    list->AddRectFilled(box.min, box.max, kBorder);
    list->AddRectFilled({box.min.x + line, box.min.y + line}, {box.max.x - line, box.max.y - line}, kBack);
    for (size_t i = 0; i < menu.items.size(); ++i) {
        const Item& item = menu.items[i];
        const Box& at = popup.items[i];
        if (item.separator()) {
            const float y = std::floor((at.min.y + at.max.y) * 0.5f);
            list->AddRectFilled({at.min.x + (kGutter - 5.0f) * scale, y}, {at.max.x, y + line}, kLine);
            continue;
        }
        const bool hot = static_cast<int>(i) == selected;
        const ImU32 color = item.enabled ? kText : kTextDisabled;
        if (hot) list->AddRectFilled(at.min, at.max, item.enabled ? kHover : kHoverDisabled);
        const ImVec2 middle{at.min.x + 11.0f * scale, std::round((at.min.y + at.max.y) * 0.5f)};
        if (item.mark != Item::Mark::None) {
            list->AddRectFilled(at.min, {at.min.x + 22.0f * scale, at.max.y}, hot ? kMarkBackHover : kMarkBack);
            if (item.mark == Item::Mark::Bullet) {
                list->AddCircleFilled(middle, 3.0f * scale, color, 16);
            } else {
                const std::array<ImVec2, 3> tick{ImVec2{middle.x - 4.0f * scale, middle.y},
                                                 ImVec2{middle.x - 1.0f * scale, middle.y + 3.0f * scale},
                                                 ImVec2{middle.x + 4.5f * scale, middle.y - 3.5f * scale}};
                list->AddPolyline(tick.data(), static_cast<int>(tick.size()), color, ImDrawFlags_None, 1.5f * scale);
            }
        }
        const float y = std::round((at.min.y + at.max.y - ImGui::GetFontSize()) * 0.5f);
        DrawLabel(list, {std::round(at.min.x + (kGutter - kFrame) * scale), y}, color, item.label, scale);
        if (!item.shortcut.empty()) {
            list->AddText({std::round(at.max.x - (kRightPad - kFrame) * scale - TextWidth(item.shortcut)), y}, color,
                          item.shortcut.c_str());
        }
        if (!item.items.empty()) {
            const float x = at.max.x - 8.0f * scale;
            const std::array<ImVec2, 3> arrow{ImVec2{x - 3.5f * scale, middle.y - 3.5f * scale}, ImVec2{x, middle.y},
                                              ImVec2{x - 3.5f * scale, middle.y + 3.5f * scale}};
            list->AddPolyline(arrow.data(), static_cast<int>(arrow.size()), color, ImDrawFlags_None, scale);
        }
    }
}

void UseBar(int title) {
    g_shown = true;
    g_title = title;
    g_levels.clear();
    g_openedByPress = false;
    g_mouse = {-1.0f, -1.0f};
    g_waitLevel = -1;
}

float DrawBar(float scale) {
    const std::vector<Item> bar = Bar();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 screen = io.DisplaySize;
    const float height = BarHeight(scale);
    // In use it covers the screen, so that nothing below the menu gets the mouse.
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(g_shown ? screen : ImVec2{screen.x, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (g_shown) ImGui::SetNextWindowFocus();
    ImGui::Begin("##menu bar", nullptr,
                 (g_shown ? 0 : ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus) |
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    ImGui::PopStyleVar(3);

    std::vector<Box> titles;
    float x = 0.0f;
    for (const Item& menu : bar) {
        const float width = std::ceil(TextWidth(PlainLabel(menu.label)) + kTitlePad * 2.0f * scale);
        titles.push_back({{x, 0.0f}, {x + width, height}});
        x += width;
    }
    const auto popups = [&] {
        std::vector<Popup> all;
        for (size_t level = 0; level < g_levels.size(); ++level) {
            const Item* menu = MenuAt(bar, level);
            if (menu == nullptr || menu->items.empty()) {
                g_levels.resize(level);
                break;
            }
            if (level == 0) {
                const Box& title = titles[static_cast<size_t>(g_title)];
                all.push_back(Measure(*menu, {title.min.x, height}, screen, scale, screen));
            } else {
                const Popup& parent = all.back();
                const Box& from = parent.items[static_cast<size_t>(g_levels[level - 1].selected)];
                all.push_back(Measure(*menu, {parent.box.max.x - kFrame * scale, from.min.y - kFrame * scale},
                                      {parent.box.min.x + kFrame * scale, 0.0f}, scale, screen));
            }
        }
        return all;
    };

    const ImVec2 mouse = io.MousePos;
    const bool moved = g_mouse.x >= 0.0f && (mouse.x != g_mouse.x || mouse.y != g_mouse.y);
    g_mouse = ImGui::IsMousePosValid() ? mouse : ImVec2{-1.0f, -1.0f};
    const bool pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const bool released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);

    int overTitle = -1;
    for (size_t i = 0; i < titles.size(); ++i)
        if (titles[i].has(mouse)) overTitle = static_cast<int>(i);
    if (!g_shown) {
        // Something else may be on top of the bar, such as a question.
        if (!ImGui::IsWindowHovered()) overTitle = -1;
        if (pressed && overTitle >= 0) UseBar(-1); // and the menu opens below
    }
    int overLevel = -1, overItem = -1;
    {
        const std::vector<Popup> open = popups();
        for (size_t level = open.size(); level-- > 0 && overLevel < 0;) {
            if (!open[level].box.has(mouse)) continue;
            overLevel = static_cast<int>(level);
            for (size_t i = 0; i < open[level].items.size(); ++i)
                if (open[level].items[i].has(mouse)) overItem = static_cast<int>(i);
        }
    }
    const Item* over = nullptr;
    if (overLevel >= 0 && overItem >= 0) {
        over = &MenuAt(bar, static_cast<size_t>(overLevel))->items[static_cast<size_t>(overItem)];
        if (over->separator()) over = nullptr;
    }
    const auto select = [&](size_t level, int item) {
        if (g_levels[level].selected != item) g_levels.resize(level + 1);
        g_levels[level].selected = item;
    };

    if (!g_shown) {
        // Only looked at.
    } else if (moved && overLevel < 0 && overTitle >= 0 && overTitle != g_title) {
        if (g_levels.empty()) g_title = overTitle;
        else OpenMenu(bar, overTitle, false);
    } else if (moved && over != nullptr) {
        const auto level = static_cast<size_t>(overLevel);
        const bool hasOpenChild = g_levels.size() > level + 1;
        if (overItem == g_levels[level].selected) {
            if (hasOpenChild) g_waitLevel = -1;
        } else if (!hasOpenChild) {
            g_levels[level].selected = overItem;
        }
        // The way from an item to its submenu may cross others, so a submenu stays open for a moment.
        const bool settled = overItem == g_levels[level].selected && (hasOpenChild || over->items.empty());
        if (!settled && (g_waitLevel != overLevel || g_waitItem != overItem)) {
            g_waitLevel = overLevel;
            g_waitItem = overItem;
            g_waitSince = Clock::now();
        }
    }
    if (g_waitLevel >= 0 && (g_waitLevel != overLevel || g_waitItem != overItem)) g_waitLevel = -1;
    if (g_waitLevel >= 0 && over != nullptr && Clock::now() - g_waitSince >= kSubmenuDelay) {
        select(static_cast<size_t>(overLevel), overItem);
        if (!over->items.empty() && over->enabled && g_levels.size() == static_cast<size_t>(overLevel) + 1)
            Choose(*over, false);
        g_waitLevel = -1;
    }

    if (pressed && g_shown) {
        g_openedByPress = false;
        if (overLevel >= 0) {
            // Chosen when the button comes up.
        } else if (overTitle >= 0) {
            if (!g_levels.empty() && overTitle == g_title) {
                g_levels.clear();
            } else {
                OpenMenu(bar, overTitle, false);
                g_openedByPress = true;
            }
        } else {
            CloseBar();
        }
    }
    if (released && g_shown && over != nullptr) {
        const auto level = static_cast<size_t>(overLevel);
        const bool childOpen = g_levels.size() > level + 1 && g_levels[level].selected == overItem;
        if (!childOpen) {
            select(level, overItem);
            Choose(*over, false);
        }
    } else if (released && g_openedByPress && overTitle < 0 && overLevel < 0) {
        CloseBar(); // dragged off the menu
    }
    if (released) g_openedByPress = false;

    ImDrawList* list = ImGui::GetWindowDrawList();
    if (BarVisible()) {
        const float line = std::max(1.0f, std::floor(scale));
        list->AddRectFilled({0.0f, 0.0f}, {screen.x, height}, kBarBack);
        for (size_t i = 0; i < bar.size(); ++i) {
            const Box& at = titles[i];
            if (static_cast<int>(i) == (g_shown ? g_title : overTitle)) {
                list->AddRectFilled(at.min, at.max, kBarBorder);
                list->AddRectFilled({at.min.x + line, at.min.y + line}, {at.max.x - line, at.max.y - line},
                                    g_levels.empty() ? kBarHover : kBarOpen);
            }
            DrawLabel(list, {std::round(at.min.x + kTitlePad * scale), std::round((height - ImGui::GetFontSize()) * 0.5f)},
                      kText, bar[i].label, scale);
        }
        const std::vector<Popup> open = popups();
        for (size_t level = 0; level < open.size(); ++level)
            DrawPopup(list, *MenuAt(bar, level), open[level], g_levels[level].selected, scale);
    }
    ImGui::End();
    return BarVisible() ? height : 0.0f;
}

} // namespace detail

PageSize DrawPage(const std::function<void()>& draw, float maxWidth, float maxHeight) {
    const float font = ImGui::GetFontSize();
    ImGui::SetNextWindowSizeConstraints({font * 16.0f, 0.0f}, {std::max(maxWidth, font * 16.0f), std::max(maxHeight, font * 5.0f)});
    ImGui::BeginChild("page", {0.0f, 0.0f}, ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize);
    ImGui::PushTextWrapPos(font * 45.0f);
    draw();
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    const ImVec2 size = ImGui::GetItemRectSize();
    const ImVec2 margin = ImGui::GetStyle().WindowPadding;
    return {size.x + margin.x * 2.0f, size.y + margin.y * 2.0f};
}

void DrawFilledPage(const std::function<void()>& draw, float width, float height) {
    ImGui::BeginChild("page", {width, height});
    ImGui::PushTextWrapPos(0.0f);
    draw();
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

namespace detail {

void DrawWindow() {
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    // ImGui knows how big the window has to be after drawing it, so it stays hidden and centered until then.
    const bool fresh = g_windowNew > 0;
    ImGui::SetNextWindowSizeConstraints({0.0f, 0.0f}, {screen.x * 0.95f, screen.y * 0.95f});
    if (fresh) ImGui::SetNextWindowFocus();
    if (fresh && --g_windowNew > 0) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.001f); // at 0 it would measure nothing
    const bool hidden = g_windowNew > 0;
    bool open = true;
    const std::string name = g_windowTitle + "###menu window " + g_windowTitle;
    if (ImGui::Begin(name.c_str(), &open,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoDocking)) {
        // Another tab can be bigger, and the game's window can get smaller: keep all of it in sight.
        const ImVec2 size = ImGui::GetWindowSize();
        const ImVec2 at = fresh ? ImVec2{std::floor((screen.x - size.x) * 0.5f), std::floor((screen.y - size.y) * 0.5f)}
                                : ImGui::GetWindowPos();
        const ImVec2 inside{std::max(0.0f, std::min(at.x, screen.x - size.x)), std::max(0.0f, std::min(at.y, screen.y - size.y))};
        ImGui::SetWindowPos(inside);
        const auto draw = g_windowDraw; // it may open another one
        const float footer = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 4.0f + ImGui::GetStyle().WindowPadding.y;
        const float most = std::max(ImGui::GetFontSize() * 5.0f, screen.y * 0.9f - ImGui::GetCursorPosY() - footer);
        if (g_windowSize.width > 0) {
            const float scale = ImGui::GetFontSize() / kFontSize;
            DrawFilledPage(draw, std::min(static_cast<float>(g_windowSize.width) * scale, screen.x * 0.9f),
                           std::min(static_cast<float>(g_windowSize.height) * scale, most));
        } else {
            DrawPage(draw, screen.x * 0.9f, most);
        }
        if (TakeCloseRequest()) open = false;
        const float right = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x; // the window's width would never shrink
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        const float width = ImGui::GetFontSize() * 75.0f / kFontSize;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - width));
        if (ImGui::Button("Close", {width, 0.0f})) open = false;
    }
    ImGui::End();
    if (hidden) ImGui::PopStyleVar();
    if (!open) g_windowDraw = nullptr;
}

} // namespace detail

Item Command(std::string label, std::function<void()> run, std::string shortcut) {
    Item item;
    item.label = std::move(label);
    item.run = std::move(run);
    item.shortcut = std::move(shortcut);
    return item;
}

Item Toggle(std::string label, bool on, std::function<void()> run, std::string shortcut) {
    Item item = Command(std::move(label), std::move(run), std::move(shortcut));
    if (on) item.mark = Item::Mark::Check;
    return item;
}

Item Choice(std::string label, bool chosen, std::function<void()> run) {
    Item item = Command(std::move(label), std::move(run));
    if (chosen) item.mark = Item::Mark::Bullet;
    return item;
}

Item Submenu(std::string label, std::vector<Item> items) {
    Item item;
    item.label = std::move(label);
    item.items = std::move(items);
    return item;
}

Item Separator() { return {}; }

Item Window(std::string label, std::string title, std::function<void()> draw, WindowSize size) {
    return Command(std::move(label), [title = std::move(title), draw = std::move(draw), size] { OpenWindow(title, draw, size); });
}

std::string PlainLabel(const std::string& label) {
    std::string plain = label;
    if (const size_t at = plain.find('&'); at != std::string::npos) plain.erase(at, 1);
    return plain;
}

void SetWindowMaker(WindowMaker maker) { detail::g_maker = maker; }

void OpenWindow(std::string title, std::function<void()> draw, WindowSize size) {
    if (detail::g_maker != nullptr && detail::g_maker(title, draw, size)) return;
    detail::g_windowSize = size;
    detail::g_windowTitle = std::move(title);
    detail::g_windowDraw = std::move(draw);
    detail::g_windowNew = 4;
}

void CloseWindow() { detail::g_closeWindow = true; }

bool TakeCloseRequest() { return std::exchange(detail::g_closeWindow, false); }

bool BarShown() { return detail::g_shown; }

bool Active() { return detail::g_shown || detail::g_windowDraw != nullptr; }

void ToggleBar() {
    using namespace detail;
    if (g_shown) {
        CloseBar();
        return;
    }
    UseBar(0);
}

float BarHeight(float scale) { return std::ceil(detail::kBarHeight * scale); }

bool BarVisible() { return detail::g_shown || detail::g_revealed; }

bool MouseOnBar() { return detail::g_mouseOnBar; }

void UseSystemBar() { detail::g_systemBar = true; }

bool HasSystemBar() { return detail::g_systemBar; }

void SetBarMode(BarMode mode, float scale) {
    using namespace detail;
    const float y = ImGui::GetIO().MousePos.y;
    const bool inside = ImGui::IsMousePosValid() && y >= 0.0f;
    if (mode != g_mode) g_revealed = false;
    g_mode = mode;
    if (mode == BarMode::AtEdge) {
        // It comes at the very edge and stays until the mouse is well below it, but not while something is dragged there.
        const float reach = g_revealed ? BarHeight(scale) * 1.5f : 2.0f * scale;
        g_revealed = inside && y < reach && (g_revealed || !ImGui::IsAnyMouseDown());
    } else {
        g_revealed = mode == BarMode::Always;
    }
    g_mouseOnBar = BarVisible() && inside && y < BarHeight(scale);
}

void CloseBar() {
    detail::g_shown = false;
    detail::g_levels.clear();
    detail::g_waitLevel = -1;
}

bool HandleKey(Key key) {
    using namespace detail;
    if (!g_shown) {
        if (key != Key::Escape || !g_windowDraw) return false;
        g_windowDraw = nullptr;
        return true;
    }
    const std::vector<Item> bar = Bar();
    const int count = static_cast<int>(bar.size());
    g_waitLevel = -1;
    const Item* menu = g_levels.empty() ? nullptr : MenuAt(bar, g_levels.size() - 1);
    const int selected = g_levels.empty() ? -1 : g_levels.back().selected;
    const Item* item = menu != nullptr && selected >= 0 && selected < static_cast<int>(menu->items.size())
                           ? &menu->items[static_cast<size_t>(selected)] : nullptr;
    const auto beside = [&](int step) {
        const int title = (g_title + step + count) % count;
        if (g_levels.empty()) g_title = title;
        else OpenMenu(bar, title, true);
    };
    switch (key) {
    case Key::Left:
        if (g_levels.size() > 1) g_levels.pop_back();
        else beside(-1);
        break;
    case Key::Right:
        if (item != nullptr && !item->items.empty() && item->enabled) Choose(*item, true);
        else beside(1);
        break;
    case Key::Up:
    case Key::Down:
        if (menu == nullptr) OpenMenu(bar, std::max(g_title, 0), true);
        else g_levels.back().selected = Next(*menu, selected, key == Key::Up ? -1 : 1);
        break;
    case Key::Enter:
        if (menu == nullptr) OpenMenu(bar, std::max(g_title, 0), true);
        else if (item != nullptr) Choose(*item, true);
        break;
    case Key::Escape:
        if (g_levels.empty()) CloseBar();
        else g_levels.pop_back();
        break;
    }
    return true;
}

bool HandleLetter(char letter) {
    using namespace detail;
    if (!g_shown) return false;
    letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    const std::vector<Item> bar = Bar();
    if (g_levels.empty()) {
        for (size_t i = 0; i < bar.size(); ++i)
            if (AccessKey(bar[i].label) == letter) OpenMenu(bar, static_cast<int>(i), true);
        return true;
    }
    const Item* menu = MenuAt(bar, g_levels.size() - 1);
    for (size_t i = 0; menu != nullptr && i < menu->items.size(); ++i) {
        if (AccessKey(menu->items[i].label) != letter) continue;
        g_levels.back().selected = static_cast<int>(i);
        Choose(menu->items[i], true);
        break;
    }
    return true;
}

void RunLater(std::function<void()> run) { detail::g_later.push_back(std::move(run)); }

void BetweenFrames(float scale, float pixels) {
    using namespace detail;
    if (ImGui::GetCurrentContext() == nullptr || ImGui::GetIO().Fonts->Locked) return;
    const float size = std::round(kFontSize * scale * pixels);
    if (!(size > 0.0f) || (Font() != nullptr && Font()->FontSize == size)) return;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    if (Font() != nullptr) atlas->Clear(); // or every change of size would leave a font behind
    if (atlas->Fonts.empty()) atlas->AddFontDefault();
    ImFont* font = AddFont(*atlas, size, kFontName);
    // ImGui rounds nothing for us: this makes a line exactly 16 units high before the caller's scale.
    if (font != nullptr) font->Scale = kFontSize / size;
}

ImFont* AddFont(ImFontAtlas& atlas, float pixels, const char* name) {
    ImFontConfig config;
    std::strncpy(config.Name, name, sizeof(config.Name) - 1);
    config.OversampleH = 2;
    static const std::array<ImWchar, 9> ranges{0x20, 0x17F, 0x370, 0x3FF, 0x400, 0x52F, 0x2010, 0x2030, 0};
    const std::filesystem::path path = detail::SystemFont();
    ImFont* font = path.empty() ? nullptr : atlas.AddFontFromFileTTF(path.string().c_str(), pixels, &config, ranges.data());
    if (font == nullptr) {
        font = atlas.AddFontFromMemoryCompressedTTF(kInter_compressed_data, static_cast<int>(kInter_compressed_size),
                                                       pixels, &config, atlas.GetGlyphRangesDefault());
    }
    return font;
}

void PushOverGame(float scale) {
    using namespace detail;
    g_savedStyle = ImGui::GetStyle();
    g_savedFontScale = ImGui::GetIO().FontGlobalScale;
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetIO().FontGlobalScale *= scale;
    PushMenuFont();
}

void PopOverGame() {
    ImGui::GetIO().FontGlobalScale = detail::g_savedFontScale;
    PopStyle();
}

void PushStyle(float scale) {
    using namespace detail;
    g_savedStyle = ImGui::GetStyle();
    ImGuiStyle style;
    ImGui::StyleColorsLight(&style);
    style.WindowPadding = {12.0f, 10.0f};
    style.FramePadding = {8.0f, 3.0f};
    style.ItemSpacing = {8.0f, 7.0f};
    style.ItemInnerSpacing = {6.0f, 4.0f};
    style.WindowBorderSize = style.PopupBorderSize = style.FrameBorderSize = 1.0f;
    style.WindowRounding = style.FrameRounding = style.PopupRounding = style.GrabRounding = style.TabRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.ScrollbarSize = 17.0f;
    style.GrabMinSize = 10.0f;
    style.WindowTitleAlign = {0.0f, 0.5f};
    style.ScaleAllSizes(scale);
    const auto set = [&style](ImGuiCol which, int r, int g, int b) {
        style.Colors[which] = ImGui::ColorConvertU32ToFloat4(IM_COL32(r, g, b, 255));
    };
    set(ImGuiCol_Text, 0, 0, 0);
    set(ImGuiCol_TextDisabled, 96, 96, 96);
    set(ImGuiCol_WindowBg, 240, 240, 240);
    set(ImGuiCol_PopupBg, 255, 255, 255);
    style.Colors[ImGuiCol_ChildBg] = {0.0f, 0.0f, 0.0f, 0.0f};
    set(ImGuiCol_Border, 173, 173, 173);
    set(ImGuiCol_TitleBg, 255, 255, 255);
    set(ImGuiCol_TitleBgActive, 255, 255, 255);
    set(ImGuiCol_TitleBgCollapsed, 255, 255, 255);
    set(ImGuiCol_FrameBg, 255, 255, 255);
    set(ImGuiCol_FrameBgHovered, 229, 241, 251);
    set(ImGuiCol_FrameBgActive, 204, 228, 247);
    set(ImGuiCol_Button, 225, 225, 225);
    set(ImGuiCol_ButtonHovered, 229, 241, 251);
    set(ImGuiCol_ButtonActive, 204, 228, 247);
    set(ImGuiCol_CheckMark, 0, 0, 0);
    set(ImGuiCol_SliderGrab, 0, 120, 215);
    set(ImGuiCol_SliderGrabActive, 0, 90, 170);
    set(ImGuiCol_Header, 204, 232, 255);
    set(ImGuiCol_HeaderHovered, 229, 243, 255);
    set(ImGuiCol_HeaderActive, 204, 232, 255);
    set(ImGuiCol_Separator, 204, 204, 204);
    set(ImGuiCol_Tab, 240, 240, 240);
    set(ImGuiCol_TabHovered, 216, 234, 249);
    set(ImGuiCol_TabSelected, 255, 255, 255);
    set(ImGuiCol_TabSelectedOverline, 0, 120, 215);
    style.Colors[ImGuiCol_ModalWindowDimBg] = {0.0f, 0.0f, 0.0f, 0.0f};
    ImGui::GetStyle() = style;
    PushMenuFont();
}

void PopStyle() {
    using namespace detail;
    if (g_fontPushed) ImGui::PopFont();
    g_fontPushed = false;
    ImGui::GetStyle() = g_savedStyle;
}

float Draw(float scale) {
    using namespace detail;
    for (auto& run : std::exchange(g_later, {})) run();
    if (g_windowDraw) DrawWindow();
    return BarVisible() ? DrawBar(scale) : 0.0f;
}

} // namespace FsMenu
