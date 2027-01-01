// A panel of settings for our screens, made of the parts of the game's own options: its panel, its rows with a name, and
// the choices beside them (ui_menu_40_00*). The names and the buttons at the lower edge are buttons of the screen's list,
// Game::SelectMenuUIBase, so moving, pressing, sounds and the help line are the game's. What is beside a name is a set of
// Game::GeneralButtonUI that only we light and move. See fs_game_menu.cpp.
#include "fs_game_menu_parts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>

#include "fs_guest.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsGameMenu {
namespace {
using FsGuest::Call;
using FsGuest::Stack;
using namespace parts;
using Kind = Row::Kind;

// Game::SelectMenuUIBase, Game::BaseChildUI, Scene::Layout::Obj and nw4r::lyt::Pane
constexpr uint32_t kSceneLayout = 0x54, kUiButtons = 0x58, kResources = 0xF8, kLayout = 0x28, kRootPane = 0x50;
constexpr uint32_t kPlace = 0x2C, kScale = 0x44, kSize = 0x4C, kFontWidth = 0xE8;

// The picture is 640 by 480 with 0 in the middle, and up is more.
struct Box { float x, y, width, height; };
constexpr Box kWhole = {0, -4, 548, 247}, kUnderTabs = {0, -18, 548, 226};
constexpr float kTabY = 107, kTabHeight = 25, kTabsWidth = 516, kTabScale = 0.75f;
constexpr float kNameLeft = -260, kNameWidth = 176, kNameToValue = 6, kValueRight = 262, kGap = 4;
constexpr float kPillHeight = 26, kFootHeight = 34, kFullAt0 = 48;    // a slider at 0 still has room for its text

struct Names {
    uint32_t scene, row, foot, pill, anchor, panel, window, light, flash, rowText, footText;
};
const Names& GetNames(CpuContext* ctx) {
    static Names names{};
    if (names.scene != 0) return names;
    const Stack stack(ctx);
    uint32_t at = Call(ctx, 0x8000D474u, {0x100});    // Memory::memalign32. They are kept, as the game keeps its own.
    const auto add = [&](const std::string& text) {
        FsGuest::WriteText(at, text);
        return std::exchange(at, at + static_cast<uint32_t>(text.size()) + 1);
    };
    names = {add("ui_menu_40_00_scene.brlyt"), add("ui_menu_40_00a"), add("ui_menu_40_00f"), add("ui_menu_40_00b"), add("n_b"),
             add("w_mainblack_00"), add("w_00"), add("w_HiLight_00"), add("w_flash_00"), add("t_00"), add("t_button_00")};
    return names;
}

struct Made {
    uint32_t button = 0, window = 0;
    std::string text;
    bool shown = false, lit = false, fresh = true;
};
uint32_t g_ui = 0;
std::array<std::array<Made, kMostChoices>, kMostRows> g_values;
std::array<Made, kMostTabs> g_tabs;
std::vector<Row> g_rows;    // as they are shown, for clicks
int g_clickedTab = -1;
// The tab under the mouse, and what was changed about it.
struct Pointed {
    uint32_t button = 0, text = 0;
    std::array<uint32_t, 2> colours{};
} g_pointed;
std::map<uint32_t, float> g_letters;    // by button: how wide its letters are by design

// The names are narrower when a drawing takes part of the panel.
struct Columns { float nameX, nameWidth, valueLeft; };
Columns GetColumns() {
    const float left = kNameLeft + g_shown->aside, width = kNameWidth * (kValueRight - left) / (kValueRight - kNameLeft);
    return {left + width / 2, width, left + width + kNameToValue};
}
float Apart(size_t slots, bool feet, bool tabs) { return slots >= 6 ? (feet ? 31.0f : 34.0f) : slots == 5 && tabs ? 35.0f : 38.0f; }

uint32_t Pane(CpuContext* ctx, uint32_t layout, uint32_t name) { return Call(ctx, 0x8006EB44u, {layout, name}); }    // get_pane
void Write(uint32_t pane, uint32_t what, float x, float y) {
    if (pane == 0) return;
    Memory::WriteFloat32(pane + what, x);
    Memory::WriteFloat32(pane + what + 4, y);
}

void Put(CpuContext* ctx, uint32_t button, uint32_t textName, const Box& box, float scale = 1) {
    const Names& names = GetNames(ctx);
    const uint32_t layout = Memory::Read32(button + kLayout), root = Memory::Read32(layout + kRootPane);
    Write(root, kPlace, box.x, box.y);
    Write(root, kScale, scale, scale);
    for (const uint32_t name : {names.window, names.light, names.flash}) Write(Pane(ctx, layout, name), kSize, box.width / scale, box.height / scale);
    if (const uint32_t text = Pane(ctx, layout, textName); text != 0) Memory::WriteFloat32(text + kSize, box.width / scale - 14);
}

void NoteLetters(CpuContext* ctx, uint32_t button, uint32_t textName) {
    if (const uint32_t pane = Pane(ctx, Memory::Read32(button + kLayout), textName); pane != 0) g_letters[button] = Memory::ReadFloat32(pane + kFontWidth);
}

void SetText(CpuContext* ctx, uint32_t button, uint32_t textName, const std::string& text) {
    const uint32_t layout = Memory::Read32(button + kLayout), pane = Pane(ctx, layout, textName);
    const auto letters = g_letters.find(button);
    if (pane == 0 || letters == g_letters.end()) return;
    Memory::WriteFloat32(pane + kFontWidth, letters->second);
    const Stack stack(ctx, 0x20);
    FsGuest::MakeString(ctx, stack.at(0), text);
    Call(ctx, 0x800DC574u, {layout, textName, stack.at(0)});    // SetLayoutAdjustText
    FsGuest::DropString(ctx, stack.at(0));
    // It fits a text to the width of its pane, so a short one gets letters that are too wide.
    if (Memory::ReadFloat32(pane + kFontWidth) > letters->second) Memory::WriteFloat32(pane + kFontWidth, letters->second);
}

// What is beside a name: where each part is, its text and whether it is lit.
struct Wanted {
    Box box;
    std::string text;
    bool lit;
};
std::vector<Wanted> Parts(const Row& row, float y) {
    const float left = GetColumns().valueLeft, width = kValueRight - left, middle = left + width / 2;
    std::vector<Wanted> parts;
    switch (row.kind) {
    case Kind::None: break;
    case Kind::Choices: {
        const float count = static_cast<float>(row.texts.size()), each = (width - kGap * (count - 1)) / count;
        for (size_t i = 0; i < row.texts.size(); ++i)
            parts.push_back({{left + each / 2 + (each + kGap) * static_cast<float>(i), y, each, kPillHeight}, row.texts[i], static_cast<int>(i) == row.at});
        break;
    }
    case Kind::Amount: {
        constexpr float kSign = 40;
        parts.push_back({{left + kSign / 2, y, kSign, kPillHeight}, "-", false});
        parts.push_back({{middle, y, width - 2 * (kSign + kGap), kPillHeight}, row.texts.at(0), true});
        parts.push_back({{left + width - kSign / 2, y, kSign, kPillHeight}, "+", false});
        break;
    }
    case Kind::Slider: {
        const float full = std::max(kFullAt0, width * static_cast<float>(row.at) / 100);
        parts.push_back({{middle, y, width, kPillHeight}, "", false});
        parts.push_back({{left + full / 2, y, full, kPillHeight}, row.texts.at(0), true});
        break;
    }
    case Kind::Link: parts.push_back({{middle, y, width, kPillHeight}, row.texts.at(0) + "  >", false}); break;
    case Kind::Text: parts.push_back({{middle, y, width, kPillHeight}, row.texts.at(0), row.lit}); break;
    }
    return parts;
}

size_t CountUsed(const std::vector<Button>& list, size_t from, size_t to) {
    return static_cast<size_t>(std::count_if(list.begin() + static_cast<std::ptrdiff_t>(from), list.begin() + static_cast<std::ptrdiff_t>(to),
                                             [](const Button& button) { return !button.label.empty(); }));
}
uint32_t ListButton(uint32_t ui, size_t i) { return Memory::Read32(ui + kUiButtons + static_cast<uint32_t>(i) * 4); }

void PickNext(const Row& row, int step) {
    const int count = std::max(1, static_cast<int>(row.texts.size()));
    const int to = step == 0 ? (row.at + 1) % count : std::clamp(row.at + step, 0, count - 1);
    if (to != row.at && row.pick) row.pick(to);
}

constexpr uint32_t kAnimation = 0xB0, kTextColours = 0xDC;    // nw4r::lyt::TextBox's: at the top and at the bottom
void UnpointTab(CpuContext* ctx) {
    const Pointed was = std::exchange(g_pointed, {});
    if (was.button == 0) return;
    Write(Memory::Read32(Memory::Read32(was.button + kLayout) + kRootPane), kScale, kTabScale, kTabScale);
    if (was.text != 0) for (uint32_t i = 0; i < 2; ++i) Memory::Write32(was.text + kTextColours + i * 4, was.colours[i]);
    Call(ctx, 0x8016CCB0u, {was.button});    // Deactivate
}
} // namespace

// It gets a little larger, and its name yellow. It stays blue, because the open tab is the orange one.
void PointAtTab(CpuContext* ctx, uint32_t ui, int tab) {
    if (ui != g_ui || ui == 0) return;
    const Made* made = tab >= 0 && static_cast<size_t>(tab) < g_tabs.size() ? &g_tabs[static_cast<size_t>(tab)] : nullptr;
    const uint32_t button = made != nullptr && made->shown && !made->lit ? made->button : 0;
    if (button == g_pointed.button) return;
    const Stack stack(ctx);
    UnpointTab(ctx);
    if (button == 0) return;
    constexpr float kLarger = 1.08f;
    constexpr uint32_t kYellow = 0xFFF05AFF;
    const uint32_t layout = Memory::Read32(button + kLayout), text = Pane(ctx, layout, GetNames(ctx).footText);
    Write(Memory::Read32(layout + kRootPane), kScale, kTabScale * kLarger, kTabScale * kLarger);
    Memory::Write32(button + kAnimation, 0);    // or it would go on changing the button
    g_pointed = {button, text, {}};
    if (text == 0) return;
    for (uint32_t i = 0; i < 2; ++i) {
        g_pointed.colours[i] = Memory::Read32(text + kTextColours + i * 4);
        Memory::Write32(text + kTextColours + i * 4, kYellow);
    }
}

parts::PanelNames parts::GetPanelNames(CpuContext* ctx) {
    const Names& names = GetNames(ctx);
    return {names.scene, names.row, names.foot, names.anchor};
}

void parts::ForgetPanel() {
    g_ui = 0;
    g_values = {};
    g_tabs = {};
    g_rows.clear();
    g_clickedTab = -1;
    g_pointed = {};
    g_letters.clear();
}

std::vector<Button> parts::PanelList(std::vector<Button> list) {
    std::vector<Button> all(kMostRows + kMostFeet);
    size_t rows = 0, feet = kMostRows;
    for (Button& button : list) {
        size_t& at = button.row.kind == Kind::None ? feet : rows;
        if (at < (button.row.kind == Kind::None ? all.size() : kMostRows)) all[at++] = std::move(button);
    }
    return all;
}

void parts::MakePanel(CpuContext* ctx, uint32_t ui) {
    const Names& names = GetNames(ctx);
    const Stack stack(ctx);
    const uint32_t scene = Memory::Read32(ui + kSceneLayout);
    const auto make = [&](Made& made, uint32_t layout, uint32_t text) {
        const uint32_t button = Call(ctx, 0x80009ACCu, {0x17C});    // Task::Heap's operator new
        if (button == 0) return;
        Call(ctx, 0x8016C7FCu, {button, ui, ui + kResources, layout});    // GeneralButtonUI's constructor
        Call(ctx, Memory::Read32(Memory::Read32(button) + 0x18), {button, scene, names.anchor});    // Link
        Call(ctx, 0x8016BD98u, {button, 0});    // BaseChildUI::Show
        NoteLetters(ctx, button, text);
        made.button = button;
        made.window = Pane(ctx, Memory::Read32(button + kLayout), names.window);
    };
    if (g_shown->tabs)
        for (Made& tab : g_tabs) make(tab, names.foot, names.footText);
    for (auto& row : g_values)
        for (Made& value : row) make(value, names.pill, names.rowText);
    for (size_t i = 0; i < kMostRows + kMostFeet; ++i) NoteLetters(ctx, ListButton(ui, i), i < kMostRows ? names.rowText : names.footText);
    g_ui = ui;
}

void parts::ShowPanel(CpuContext* ctx, uint32_t ui, const std::vector<Button>& list) {
    if (ui != g_ui || list.size() != kMostRows + kMostFeet) return;
    const Names& names = GetNames(ctx);
    const Stack stack(ctx);
    UnpointTab(ctx);    // until the mouse is looked at again
    const auto show = [&](Made& made, const Wanted* want, uint32_t text, float scale = 1) {
        if (made.button == 0) return;
        if (made.shown != (want != nullptr)) Call(ctx, 0x8016BD98u, {made.button, want != nullptr});
        made.shown = want != nullptr;
        if (want == nullptr) return;
        Put(ctx, made.button, text, want->box, scale);
        if (made.fresh || made.text != want->text) SetText(ctx, made.button, text, want->text);
        if (made.fresh || made.lit != want->lit) Call(ctx, want->lit ? 0x8016CC24u : 0x8016CCB0u, {made.button});    // Activate, Deactivate
        made.text = want->text;
        made.lit = want->lit;
        made.fresh = false;
    };

    const bool tabs = g_shown->tabs != nullptr;
    const Box& box = tabs ? kUnderTabs : kWhole;
    const uint32_t panel = Pane(ctx, Memory::Read32(ui + kSceneLayout), names.panel);
    Write(panel, kPlace, box.x, box.y);
    Write(panel, kSize, box.width, box.height);
    if (tabs) {
        constexpr uint32_t kStill = 0;
        const std::vector<const Screen*> screens = g_shown->tabs();
        const float each = kTabsWidth / static_cast<float>(std::max<size_t>(1, screens.size()));
        for (size_t i = 0; i < g_tabs.size(); ++i) {
            if (i >= screens.size()) { show(g_tabs[i], nullptr, names.footText); continue; }
            const Wanted want = {{each * (static_cast<float>(i) + 0.5f) - kTabsWidth / 2, kTabY, each - 4, kTabHeight}, screens[i]->title(), screens[i] == g_shown};
            show(g_tabs[i], &want, names.footText, kTabScale);
            // The light of a selected button goes up and down. The tab would look like another one at times.
            if (!want.lit || g_tabs[i].button == 0) continue;
            ctx->fpr[1].d = 15;    // of 31 frames: the brightest
            Call(ctx, 0x80071B6Cu, {Memory::Read32(g_tabs[i].button + kLayout), 0});    // Scene::Layout::Obj::SetFrame
            Memory::Write32(g_tabs[i].button + kAnimation, kStill);
        }
    }

    const size_t rows = CountUsed(list, 0, kMostRows), feet = CountUsed(list, kMostRows, list.size());
    const size_t slots = std::max(rows, std::min(g_shown->slots, kMostRows));
    const float apart = Apart(slots, feet != 0, tabs);
    const Columns columns = GetColumns();
    const float middle = box.y + (feet != 0 ? 11.0f : 0.0f);
    g_rows.clear();
    for (size_t i = 0; i < kMostRows; ++i) {
        const bool used = i < rows;
        const float y = middle + apart * (static_cast<float>(slots - 1) / 2 - static_cast<float>(i));
        const uint32_t name = ListButton(ui, i);
        Call(ctx, 0x8016BD98u, {name, used});
        if (used) {
            Put(ctx, name, names.rowText, {columns.nameX, y, columns.nameWidth, 27});
            SetText(ctx, name, names.rowText, list[i].label);
            g_rows.push_back(list[i].row);
        }
        const std::vector<Wanted> wanted = used ? Parts(list[i].row, y) : std::vector<Wanted>{};
        for (size_t part = 0; part < g_values[i].size(); ++part) show(g_values[i][part], part < wanted.size() ? &wanted[part] : nullptr, names.rowText);
    }
    const float width = feet <= 1 ? 208.0f : 180.0f;
    std::vector<uint32_t> order;    // of the buttons that can be selected, from the top
    for (uint32_t i = 0; i < rows; ++i) order.push_back(i);
    for (size_t i = 0; i < kMostFeet; ++i) {
        const uint32_t button = ListButton(ui, kMostRows + i);
        const bool used = i < feet;
        Call(ctx, 0x8016BD98u, {button, used});
        if (!used) continue;
        Put(ctx, button, names.footText, {(width + 12) * (static_cast<float>(i) - static_cast<float>(feet - 1) / 2), box.y - box.height / 2 + 4, width, kFootHeight});
        SetText(ctx, button, names.footText, list[kMostRows + i].label);
        order.push_back(static_cast<uint32_t>(kMostRows + i));
    }
    // Where up and down lead, past the buttons that aren't used.
    constexpr uint32_t kRoutes = 0x114, kRoutesSize = 0x1C;
    for (size_t i = 0; i < order.size(); ++i) {
        const uint32_t route = ui + kRoutes + order[i] * kRoutesSize;
        Memory::Write32(route, order[(i + order.size() - 1) % order.size()]);
        Memory::Write32(route + 4, order[(i + 1) % order.size()]);
    }
}

float RowHeight(size_t row, size_t rows, bool feet) {
    return kWhole.y + (feet ? 11.0f : 0.0f) + Apart(rows, feet, false) * (static_cast<float>(rows - 1) / 2 - static_cast<float>(row));
}

const Screen* parts::OtherTab(int step) {
    const std::vector<const Screen*> screens = g_shown->tabs();
    const auto at = std::ranges::find(screens, g_shown) - screens.begin(), count = static_cast<std::ptrdiff_t>(screens.size());
    return count == 0 ? nullptr : screens[static_cast<size_t>((at + step + count) % count)];
}

const Screen* parts::TakeClickedTab() {
    const int at = std::exchange(g_clickedTab, -1);
    const std::vector<const Screen*> screens = g_shown->tabs();
    return at < 0 || static_cast<size_t>(at) >= screens.size() ? nullptr : screens[static_cast<size_t>(at)];
}

std::vector<Part> PanelParts(uint32_t ui) {
    std::vector<Part> parts;
    if (ui != g_ui || ui == 0) return parts;
    for (size_t i = 0; i < g_tabs.size(); ++i)
        if (g_tabs[i].shown) parts.push_back({g_tabs[i].button, -1, static_cast<int>(i)});
    for (size_t row = 0; row < g_values.size(); ++row)
        for (size_t i = g_values[row].size(); i-- > 0;)    // the last is on top
            if (g_values[row][i].shown)
                parts.push_back({g_values[row][i].button, static_cast<int>(row), static_cast<int>(i),
                                 row < g_rows.size() && g_rows[row].kind == Kind::Slider ? g_values[row][0].window : 0});
    return parts;
}

void ClickPart(const Part& part, float along) {
    if (part.row < 0) {
        g_clickedTab = part.number;
        return;
    }
    if (static_cast<size_t>(part.row) >= g_rows.size()) return;
    const Row row = g_rows[static_cast<size_t>(part.row)];    // a copy: picking may ask for the rows again
    if (!row.pick) return;
    if (row.kind == Kind::Slider) {
        const int to = std::clamp(static_cast<int>(std::lround(along * 10)) * 10, 0, 100);
        if (to == row.at) return;
        row.pick(to);
    } else if (row.kind == Kind::Link || row.kind == Kind::Text || (row.kind == Kind::Choices && part.number != row.at)) row.pick(part.number);
    else if (row.kind == Kind::Amount && part.number != 1) row.pick(part.number - 1);
    Refresh();
}

// ---- making rows ----

Button Choice(std::string label, std::string help, std::vector<std::string> choices, int at, std::function<void(int)> pick) {
    Row row{Kind::Choices, std::move(choices), at, std::move(pick)};
    return {std::move(label), std::move(help), {}, [row](int step) { PickNext(row, step); }, row};
}

Button Switch(std::string label, std::string help, bool on, std::function<void(bool)> set) {
    return Choice(std::move(label), std::move(help), {Words("Off", "Non", "No"), Words("On", "Oui", "Sí")}, on ? 1 : 0,
                  [set = std::move(set)](int choice) { set(choice == 1); });
}

Button Amount(std::string label, std::string help, std::string value, std::function<void(int)> change, std::function<void()> chosen) {
    return {std::move(label), std::move(help), std::move(chosen), change, {Kind::Amount, {std::move(value)}, 0, change}};
}

Button Slider(std::string label, std::string help, int percent, std::function<void(int)> set) {
    const auto change = [percent, set](int step) { set(step == 0 ? (percent >= 100 ? 0 : percent + 10) : std::clamp(percent + step * 10, 0, 100)); };
    return {std::move(label), std::move(help), {}, change, {Kind::Slider, {std::to_string(percent) + "%"}, percent, set}};
}

Button Link(std::string label, std::string help, std::string value, std::function<void()> chosen) {
    return {std::move(label), std::move(help), chosen, {}, {Kind::Link, {std::move(value)}, 0, [chosen](int) { chosen(); }}};
}

Button Info(std::string label, std::string help, std::string value, std::function<void()> chosen) {
    const auto pick = [chosen](int) { if (chosen) chosen(); };
    return {std::move(label), std::move(help), chosen, {}, {Kind::Text, {std::move(value)}, 0, pick}};
}

Button Typed(std::string label, std::string help, std::string value, Field& field) {
    const bool typing = g_typing == &field;
    const auto begin = [&field] { g_typing = &field; };
    return {std::move(label), std::move(help), begin, {}, {Kind::Text, {typing ? WithCursor(field) : std::move(value)}, 0, [begin](int) { begin(); }, typing, &field}};
}
} // namespace FsGameMenu
