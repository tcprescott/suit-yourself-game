// Lists with details beside them; see fs_list_panel.h.
//
// It works like the room browser (fs_room_browser.cpp): a screen of ours in the game's menus with a single empty button
// below the picture, so the title bar, the help line and Back are the game's. The rest is drawn here, and the buttons are
// read here.
#include "fs_list_panel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <utility>

#include "fs_game_menu_parts.h"
#include "fs_input.h"
#include "fs_panel_art.h"
#include "fs_picture_text.h"
#include "fs_test_state.h"

namespace FsListPanel {
namespace parts = FsGameMenu::parts;
using parts::kCancel, parts::kDown, parts::kNext, parts::kOk, parts::kPrevious, parts::kUp;
using FsGameMenu::Words;
using FsPanelArt::Box;
namespace ListPanel {    // named, because the runtime's files are compiled together

enum class Focus { List, Actions, Below };
struct Place {    // where the player was, for when they come back from a screen further on
    int tab = 0;
    std::string key;
};

const List* g_list = nullptr;    // the one that is open
int g_open = 0;                  // frames in which it still counts as open: it doesn't run in every one
std::map<const List*, Place> g_places;
std::vector<std::string> g_tabs;
std::vector<Entry> g_entries;
std::vector<Action> g_below;
int g_tab = 0, g_row = 0, g_first = 0, g_hoverTab = -1;
std::string g_key;
Focus g_focus = Focus::List;
size_t g_button = 0;
bool g_drags = false;            // the mouse holds the bar
bool g_sure = false;             // the selected button was pressed once, and asks

// ---- where everything is, in the units of fs_panel_art.h. "Next tab" begins at 384, so the panel ends before it ----

constexpr Box kPanel{-280, 119, 280, 367};
constexpr float kLeft = -266, kRight = 266, kTop = 126, kBottom = 356, kTabHigh = 21, kTabGap = 6, kRowNext = 28, kRowHigh = 25, kButtonHigh = 27,
                kButtonNext = 31, kSwitchWide = 42;

// Most of the width is the list's, or the text's beside it.
bool LongTexts() { return g_list != nullptr && g_list->longTexts && g_list->longTexts(g_tab); }
float ListRight() { return LongTexts() ? -68.0f : 52.0f; }
float CardLeft() { return ListRight() + 20; }
float ListTop() { return g_tabs.empty() ? kTop : kTop + 28; }
int Rows() { return static_cast<int>((kBottom - (g_below.empty() ? 0.0f : 34.0f) - ListTop() + kRowNext - kRowHigh) / kRowNext); }
Box TabBox(int tab) {
    const float count = static_cast<float>(g_tabs.size()), each = (kRight - kLeft - kTabGap * (count - 1)) / count, left = kLeft + (each + kTabGap) * static_cast<float>(tab);
    return {left, kTop, left + each, kTop + kTabHigh};
}
Box RowBox(int row) {
    const float top = ListTop() + kRowNext * static_cast<float>(row);
    return {kLeft, top, ListRight(), top + kRowHigh};
}
Box BarBox() { return {ListRight() + 4, ListTop(), ListRight() + 9, RowBox(Rows() - 1).bottom}; }
Box CardBox() { return {CardLeft(), ListTop(), kRight, kBottom}; }
Box BelowBox(size_t i) {
    constexpr float kGap = 8;
    const float count = static_cast<float>(g_below.size()), each = (ListRight() - kLeft - kGap * (count - 1)) / count, left = kLeft + (each + kGap) * static_cast<float>(i);
    return {left, kBottom - kButtonHigh, left + each, kBottom};
}
// The buttons beside the list stand at its lower end.
std::vector<Box> ActionBoxes(const std::vector<Action>& actions) {
    const float left = CardLeft() + 9, right = kRight - 9, middle = (left + right) / 2;
    std::vector<Box> boxes;
    float top = 0;
    for (size_t i = 0; i < actions.size(); ++i) {
        const bool second = actions[i].half && !boxes.empty() && actions[i - 1].half && boxes.back().left == left;
        if (second) top -= kButtonNext;
        boxes.push_back({second ? middle + 3 : left, top, actions[i].half && !second ? middle - 3 : right, top + kButtonHigh});
        top += kButtonNext;
    }
    for (Box& box : boxes) box.top += kBottom - 3 - top, box.bottom += kBottom - 3 - top;
    return boxes;
}

// ---- what is chosen ----

const Entry* Current() { return g_entries.empty() ? nullptr : &g_entries[static_cast<size_t>(g_row)]; }
bool OnLine(const Entry& entry) { return entry.state != Switch::None; }    // the first action is the switch, so it needs no button
std::vector<Action> Buttons() {
    const Entry* entry = Current();
    if (entry == nullptr) return {};
    std::vector<Action> buttons = entry->actions;
    if (OnLine(*entry) && !buttons.empty()) buttons.erase(buttons.begin());
    return buttons;
}

void Select(int row) {
    if (g_entries.empty()) {
        g_key.clear();
        g_row = g_first = 0;
        return;
    }
    g_row = std::clamp(row, 0, static_cast<int>(g_entries.size()) - 1);
    g_key = g_entries[static_cast<size_t>(g_row)].key;
    g_first = std::clamp(g_first, std::max(0, g_row - Rows() + 1), g_row);
    g_first = std::min(g_first, std::max(0, static_cast<int>(g_entries.size()) - Rows()));
}
// Lines come and go while the list is open. The selected one stays selected wherever it is now.
void Follow() {
    g_tabs = g_list->tabs ? g_list->tabs() : std::vector<std::string>{};
    g_tab = std::clamp(g_tab, 0, std::max(0, static_cast<int>(g_tabs.size()) - 1));
    g_entries = g_list->entries(g_tab);
    const auto found = std::ranges::find(g_entries, g_key, &Entry::key);
    if (found == g_entries.end() && g_focus == Focus::Actions) g_focus = Focus::List, g_sure = false;    // a press meant for what is gone
    Select(found == g_entries.end() ? g_row : static_cast<int>(found - g_entries.begin()));
    g_below = g_list->below ? g_list->below() : std::vector<Action>{};
    const size_t count = g_focus == Focus::Actions ? Buttons().size() : g_focus == Focus::Below ? g_below.size() : 1;
    if (count == 0) g_focus = Focus::List;
    if (g_button >= count) g_button = 0, g_sure = false;
}
void SetFocus(Focus focus, size_t button = 0) {
    if (focus != g_focus || button != g_button) g_sure = false;
    g_focus = focus;
    g_button = button;
}
void ShowTab(int tab) {
    if (g_tabs.empty()) return;
    const int count = static_cast<int>(g_tabs.size());
    g_tab = (tab + count) % count;
    g_row = g_first = 0;
    SetFocus(Focus::List);
    Follow();
}

// ---- what the player does ----

void Run(const Action& action) {
    if (!action.sure.empty() && !std::exchange(g_sure, !g_sure)) return;
    if (const auto run = action.run) run();    // a copy: it may change the list
    Follow();
}
void ChooseLine() {
    const Entry* entry = Current();
    if (entry == nullptr || entry->actions.empty()) return;
    if (OnLine(*entry) || (entry->actions.size() == 1 && entry->actions[0].sure.empty())) Run(Action(entry->actions[0]));
    else SetFocus(Focus::Actions);
}
void PressButton() {
    const std::vector<Action> buttons = g_focus == Focus::Actions ? Buttons() : g_below;
    if (g_button < buttons.size()) Run(buttons[g_button]);
}

// The button that lies that way from the selected one.
std::optional<size_t> Beside(bool up, bool down, bool left, bool right) {
    const std::vector<Box> boxes = ActionBoxes(Buttons());
    if (g_button >= boxes.size()) return std::nullopt;
    const Box now = boxes[g_button];
    std::optional<size_t> best;
    for (size_t i = 0; i < boxes.size(); ++i) {
        const Box& box = boxes[i];
        const bool level = box.top == now.top, fits = up ? box.top < now.top : down ? box.top > now.top : level && (left ? box.left < now.left : right && box.left > now.left);
        if (!fits) continue;
        const auto distance = [&](const Box& other) { return std::abs(other.top - now.top) * 10 + std::abs(other.left - now.left); };
        if (!best || distance(box) < distance(boxes[*best])) best = i;
    }
    return best;
}

void Press(uint32_t pressed) {
    if ((pressed & (kNext | kPrevious)) != 0) return ShowTab(g_tab + ((pressed & kNext) != 0 ? 1 : -1));
    const bool up = (pressed & kUp) != 0, down = (pressed & kDown) != 0, left = (pressed & parts::kLeft) != 0, right = (pressed & parts::kRight) != 0;
    switch (g_focus) {
    case Focus::List:
        if (up) Select(g_row - 1);
        else if (down && g_row + 1 < static_cast<int>(g_entries.size())) Select(g_row + 1);
        else if (down && !g_below.empty()) SetFocus(Focus::Below);
        else if (right && !Buttons().empty() && (g_tabs.empty() || OnLine(*Current()))) SetFocus(Focus::Actions);
        else if (left || right) ShowTab(g_tab + (right ? 1 : -1));
        break;
    case Focus::Actions:
        if (const auto to = Beside(up, down, left, right)) SetFocus(Focus::Actions, *to);
        else if (left) SetFocus(Focus::List);
        break;
    case Focus::Below:
        if (up && !g_entries.empty()) SetFocus(Focus::List);
        else if (left && g_button > 0) SetFocus(Focus::Below, g_button - 1);
        else if (right && g_button + 1 < g_below.size()) SetFocus(Focus::Below, g_button + 1);
        break;
    }
    if ((pressed & kOk) == 0) return;
    if (g_focus == Focus::List) ChooseLine();
    else PressButton();
}

// Scrolls without going to another line, unless the selected one would leave the view.
void Scroll(int rows) {
    const int first = std::clamp(g_first + rows, 0, std::max(0, static_cast<int>(g_entries.size()) - Rows()));
    if (first == g_first) return;
    g_first = first;
    if (g_row < g_first || g_row >= g_first + Rows()) SetFocus(Focus::List), Select(std::clamp(g_row, g_first, g_first + Rows() - 1));
}

// The bar's handle comes to where the mouse is.
void DragTo(float y) {
    const Box bar = BarBox();
    Scroll(static_cast<int>(std::lround((y - bar.top) / bar.height() * static_cast<float>(g_entries.size()) - static_cast<float>(Rows()) / 2)) - g_first);
}

// Pointing at something selects it, as in the game's own lists, except for the tabs. But the way from a line to its
// buttons leads over other lines, so once the buttons are in use a line has to be clicked.
void Point(float x, float y, bool click) {
    g_hoverTab = -1;
    for (int tab = 0; tab < static_cast<int>(g_tabs.size()); ++tab) {
        if (!TabBox(tab).has(x, y)) continue;
        g_hoverTab = tab;
        if (click) ShowTab(tab);
        return;
    }
    for (int row = 0; row < Rows() && g_first + row < static_cast<int>(g_entries.size()); ++row) {
        if (!RowBox(row).has(x, y)) continue;
        const Entry& entry = g_entries[static_cast<size_t>(g_first + row)];
        // With buttons beside it, a click chooses the line.
        const bool follows = entry.actions.size() <= 1;
        if (!click && !follows) return;
        SetFocus(Focus::List);
        Select(g_first + row);
        if (click && follows) ChooseLine();
        else if (click && OnLine(entry) && x >= ListRight() - kSwitchWide - 12) ChooseLine();
        return;
    }
    const std::vector<Box> buttons = ActionBoxes(Buttons());
    for (size_t i = 0; i < buttons.size(); ++i) {
        if (!buttons[i].has(x, y)) continue;
        SetFocus(Focus::Actions, i);
        if (click) PressButton();
        return;
    }
    for (size_t i = 0; i < g_below.size(); ++i) {
        if (!BelowBox(i).has(x, y)) continue;
        SetFocus(Focus::Below, i);
        if (click) PressButton();
        return;
    }
    if (const Box bar = BarBox(); click && x >= bar.left - 3 && x < bar.right + 3 && y >= bar.top && y < bar.bottom) {
        g_drags = true;
        DragTo(y);
    }
}

// ---- the picture ----

using FsPictureText::Side;
using FsPictureText::Write;

// A switch says its state by place, color and word, because green and grey alone look the same to some players.
void DrawSwitch(ImDrawList& list, const FsPictureText::Area& p, float right, float middle, Switch state) {
    const float u = p.unit, high = 17, left = right - kSwitchWide, round = high / 2;
    const bool on = state != Switch::Off, broken = state == Switch::Broken;
    list.AddRectFilled(p.at(left, middle - round), p.at(right, middle + round), broken ? IM_COL32(190, 44, 32, 255) : on ? IM_COL32(24, 160, 84, 255) : IM_COL32(44, 40, 78, 255), round * u);
    list.AddRect(p.at(left, middle - round), p.at(right, middle + round), IM_COL32(255, 255, 255, on ? 255 : 150), round * u, 0, 1.2f * u);
    list.AddCircleFilled(p.at(on ? right - round : left + round, middle), (round - 2.6f) * u, on ? FsPanelArt::kWhite : IM_COL32(190, 190, 214, 255));
    const std::string text = broken ? "!" : on ? Words("On", "Oui", "Sí") : Words("Off", "Non", "No");
    Write(list, p.at(on ? left + 14 : right - 15, middle - 6.4f), 11.5f * u, on ? FsPanelArt::kWhite : IM_COL32(214, 214, 232, 255), text, 20 * u, Side::Middle, 0.25f * u);
}

ImU32 ColorOf(Tone tone) {
    return tone == Tone::Soft ? FsPanelArt::kSoft : tone == Tone::Good ? IM_COL32(14, 112, 62, 255) : tone == Tone::Bad ? FsPanelArt::kWarn : FsPanelArt::kInk;
}

void DrawCard(ImDrawList& list, const FsPictureText::Area& p, const Entry& entry, const std::vector<Action>& buttons) {
    const Box card = CardBox();
    const std::vector<Box> boxes = ActionBoxes(buttons);
    const float u = p.unit, left = card.left + 11, most = (card.width() - 22) * u;
    const float bottom = p.at(0, boxes.empty() ? card.bottom - 6 : boxes[0].top - 6).y;
    // Writes all texts and returns where they end.
    const auto write = [&](float scale, bool seen) {
        ImVec2 at = p.at(left, card.top + 7);
        // Never into the buttons: a text gets as many lines as there is room for. Without `seen` it gets all that it needs, and nothing shows.
        const auto paragraph = [&](float size, ImU32 color, const std::string& text, size_t lines, float thick, float after) {
            const float high = size * scale * u, room = seen ? (bottom - at.y) / (high * 1.25f) + 0.01f : 99;
            if (room < 1) return;
            at.y += FsPictureText::WriteParagraph(list, at, high, seen ? color : IM_COL32(0, 0, 0, 0), text, most, std::min(lines, static_cast<size_t>(room)), thick * u) + after * scale * u;
        };
        paragraph(17, FsPanelArt::kInk, entry.title.empty() ? entry.name : entry.title, 2, 0.4f, 1);
        paragraph(12, FsPanelArt::kSoft, entry.under, 2, 0.15f, 8);
        float last = at.y;    // without the space after the last text
        for (const Text& text : entry.texts) {
            if (text.text.empty()) continue;
            if (!text.heading.empty()) paragraph(12, ColorOf(text.tone), text.heading, 1, 0.35f, 0);
            for (size_t from = 0, to = 0; to != std::string::npos; from = to + 1) {
                to = text.text.find('\n', from);
                paragraph(13, text.heading.empty() ? ColorOf(text.tone) : FsPanelArt::kInk, text.text.substr(from, to - from), 20, 0.15f, 0);
            }
            last = at.y;
            at.y += 7 * scale * u;
        }
        return last;
    };
    // Long texts are written smaller, down to a size that can still be read.
    float scale = 1;
    while (scale > 0.8f && write(scale, false) > bottom) scale -= 0.05f;
    write(scale, true);
    for (size_t i = 0; i < buttons.size(); ++i) {
        const bool selected = g_focus == Focus::Actions && g_button == i;
        FsPanelArt::Go(list, p, boxes[i], selected && g_sure ? buttons[i].sure : buttons[i].label, "", selected);
    }
}

void DrawPanel(ImDrawList& list, const FsPictureText::Area& p) {
    const float u = p.unit;
    FsPanelArt::Frame(list, p, kPanel);
    for (int tab = 0; tab < static_cast<int>(g_tabs.size()); ++tab) {
        const Box box = TabBox(tab);
        FsPanelArt::Pill(list, p, box, g_tabs[static_cast<size_t>(tab)], tab == g_tab, false);
        if (tab == g_hoverTab && tab != g_tab)
            list.AddRect(p.at(box.left - 1, box.top - 1), p.at(box.right + 1, box.bottom + 1), FsPanelArt::kWhite, (box.height() / 2 + 1) * u, 0, 1.8f * u);
    }
    const Box card = CardBox();
    list.AddRectFilled(p.at(card.left, card.top), p.at(card.right, card.bottom), IM_COL32(255, 255, 255, 150), 5 * u);
    for (int i = 0; i < Rows() && g_first + i < static_cast<int>(g_entries.size()); ++i) {
        const Entry& entry = g_entries[static_cast<size_t>(g_first + i)];
        const Box box = RowBox(i);
        const bool selected = g_first + i == g_row;
        FsPanelArt::Row(list, p, box, "", "", selected);
        if (selected && g_focus == Focus::List)
            list.AddRect(p.at(box.left - 2, box.top - 2), p.at(box.right + 2, box.bottom + 2), IM_COL32(255, 255, 255, 235), 2 * u, 0, 1.8f * u);
        const float middle = (box.top + box.bottom) / 2;
        float used = entry.state == Switch::None ? 0 : kSwitchWide + 8;
        if (entry.state != Switch::None) DrawSwitch(list, p, box.right - 7, middle, entry.state);
        else if (!entry.mark.empty())
            used = Write(list, p.at(box.right - 10, middle - 6.6f), 12 * u, selected ? FsPanelArt::kWhite : IM_COL32(227, 220, 255, 255), entry.mark, box.width() / 2 * u, Side::Right, 0.15f * u) / u + 8;
        Write(list, p.at(box.left + 10, middle - 8), 14.5f * u, FsPanelArt::kWhite, entry.name, (box.width() - 20 - used) * u, Side::Left, 0.25f * u);
    }
    FsPanelArt::ScrollBar(list, p, BarBox(), static_cast<size_t>(g_first), static_cast<size_t>(Rows()), g_entries.size());
    if (const Entry* entry = Current()) DrawCard(list, p, *entry, Buttons());
    else if (g_list->empty)
        FsPictureText::WriteParagraph(list, p.at(kLeft + 4, ListTop() + 8), 15 * u, FsPanelArt::kInk, g_list->empty(g_tab), (ListRight() - kLeft - 8) * u, 6, 0.2f * u);
    for (size_t i = 0; i < g_below.size(); ++i) {
        const bool selected = g_focus == Focus::Below && g_button == i;
        FsPanelArt::Go(list, p, BelowBox(i), selected && g_sure ? g_below[i].sure : g_below[i].label, "", selected);
    }
}

// For tests that follow the game without looking at pictures: what the panel says, and where.
void NoteWords() {
    const auto picture = FsPictureText::Picture();
    if (!picture) return;
    const auto note = [&](const std::string& words, const Box& box) {
        FsTestState::Note(words, 0.5f + (box.left + box.right) / 4 / picture->halfWidth, (box.top + box.bottom) / 2 / 480);
    };
    for (size_t tab = 0; tab < g_tabs.size(); ++tab) note(g_tabs[tab], TabBox(static_cast<int>(tab)));
    for (int i = 0; i < Rows() && g_first + i < static_cast<int>(g_entries.size()); ++i) note(g_entries[static_cast<size_t>(g_first + i)].name, RowBox(i));
    if (const Entry* entry = Current()) for (const Text& text : entry->texts) {
        note(text.heading, CardBox());
        note(text.text, CardBox());
    }
    const std::vector<Action> buttons = Buttons();
    const std::vector<Box> boxes = ActionBoxes(buttons);
    for (size_t i = 0; i < buttons.size(); ++i) note(g_sure && g_focus == Focus::Actions && g_button == i ? buttons[i].sure : buttons[i].label, boxes[i]);
    for (size_t i = 0; i < g_below.size(); ++i) note(g_sure && g_focus == Focus::Below && g_button == i ? g_below[i].sure : g_below[i].label, BelowBox(i));
}

std::string HelpOf(const List& list) {
    const std::string help = list.help ? list.help() : std::string();
    return help.empty() ? " " : help;    // a button that starts without a help line never gets one
}

void EachFrame(const List& list, const std::function<void()>& also) {
    if (g_open == 0 || g_list != &list) {
        if (g_list != nullptr) g_places[g_list] = {g_tab, g_key};
        g_list = &list;
        const Place place = g_places[&list];
        g_tab = place.tab;
        g_key = place.key;
        g_row = g_first = 0;
        g_hoverTab = -1;
        g_focus = Focus::List;
        g_sure = false;
    }
    g_open = 4;
    Follow();
    static std::string help;
    if (std::string now = HelpOf(list); now != help) {
        help = std::move(now);
        FsGameMenu::Refresh();
    }
    if (also) also();
}
} // namespace ListPanel
using namespace ListPanel;

FsGameMenu::Screen MakeScreen(const List& list, FsGameMenu::Screen like) {
    like.buttons = [&list] { return std::vector<FsGameMenu::Button>{{"", HelpOf(list), {}}}; };
    like.each = [&list, also = like.each] { EachFrame(list, also); };
    like.lower = 1000;
    if (list.tabs) {
        // The tabs are drawn here. This is for the prompt below, "Next tab", instead of "With friends".
        like.tabs = [] { return std::vector<const FsGameMenu::Screen*>{}; };
        like.heading = like.title;
    }
    return like;
}

void SelectNext(const List& list, std::string key, int tab) {
    g_places[&list] = {tab, std::move(key)};
    if (g_list == &list) g_list = nullptr;    // or leaving it would overwrite that
}
std::string Selected() { return g_key; }
int Tab() { return g_tab; }

void TakeButtons(uint32_t& hold, uint32_t& other) {
    static uint32_t before = 0;
    static int frames = 0;
    const uint32_t now = hold | other;
    if (g_open == 0) {
        before = now;    // what opened the screen isn't for the panel
        return;
    }
    if (--g_open == 0) return;
    constexpr uint32_t kWays = kUp | kDown | parts::kLeft | parts::kRight;
    constexpr int kFirst = 18, kThen = 5;    // frames until a button that is held counts again, as in the other screens
    frames = now != 0 && now == before ? frames + 1 : 0;
    const bool again = frames >= kFirst && (frames - kFirst) % kThen == 0;
    const uint32_t pressed = (now & ~before) | (again ? now & kWays : 0);
    before = now;
    if (g_list == nullptr || (g_list->busy && g_list->busy())) {
        NoteWords();
        hold &= kCancel;
        other &= kCancel;
        return;
    }
    if (pressed != 0) Press(pressed);
    if (const int wheel = FsInput::TakeWheel(); wheel != 0) Scroll(-wheel);
    if (const FsInput::Pointer pointer = FsInput::GetPointer(); pointer.inside) {
        g_drags = g_drags && FsInput::ClickStillDown();
        if (const auto picture = FsPictureText::Picture()) {
            const float x = pointer.x * picture->halfWidth, y = (pointer.y + 1) * 240;
            if (g_drags) DragTo(y);
            else if (!pointer.active) {}
            else if (kPanel.has(x, y)) Point(x, y, FsInput::TakeClick());
            else g_hoverTab = -1;
        }
    }
    NoteWords();
    hold &= kCancel;
    other &= kCancel;
}

void BetweenFrames() {
    if (g_open > 0) FsPictureText::NeedFont();
}

void Draw() {
    if (g_open == 0 || g_list == nullptr) return;
    if (const auto picture = FsPictureText::Picture()) DrawPanel(*ImGui::GetBackgroundDrawList(), *picture);
}

} // namespace FsListPanel
