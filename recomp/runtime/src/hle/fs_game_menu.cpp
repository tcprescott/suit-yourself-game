// Screens and buttons of our own in the game's original menus.
//
// The game knows its menu screens by number, in many tables. So a screen of ours takes the number of one of its own:
// the records screen, which is nothing but a list of three buttons (Game::RecordScene with Game::RecordUI). While it
// is being made it gets our buttons, and from then on our code runs in place of its own. The buttons themselves are
// Game::SelectMenuUIBase, which most menus use, so opening, moving, sounds and the mouse are the game's.
//
// The main menu (Game::TopMenuUI) has room for five round buttons. The sixth is made here and takes the place of the
// fifth, in the object and in the table of what the buttons do, for as long as it is the selected one.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_game_menu_parts.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <utility>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_card_picture.h"
#include "fs_guest.h"
#include "fs_match_setup.h"
#include "fs_input.h"
#include "fs_invitation.h"
#include "fs_original_options.h"
#include "fs_own_screens.h"
#include "fs_party_join.h"
#include "fs_prompts.h"
#include "fs_replay.h"
#include "fs_statistics_page.h"
#include "fs_test_play.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsGameMenu {
namespace parts {
std::optional<Destination> g_going;
std::optional<Message> g_toShow;
bool g_refresh = false;
const Screen* g_shown = nullptr;    // the scene that runs is this one
Field* g_typing = nullptr;
} // namespace parts

namespace {
using namespace parts;
using FsGuest::Call;
using FsGuest::Stack;
using ::GuestFunctions::NextTranslation;

int32_t ReadInt(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }
// Calls virtual function number `slot` of an object.
void CallVirtual(CpuContext* ctx, uint32_t object, uint32_t offset, uint32_t a, uint32_t b = 0) {
    Call(ctx, Memory::Read32(Memory::Read32(object) + offset), {object, a, b});
}

// ---- texts ----

constexpr uint32_t kFirstText = 0x30000000u;    // the custom boards have those from 0x40000000
enum : uint32_t { kTitle, kOtherTitle, kNextTab, kPreviousTab, kMessage, kRoundLabel, kRoundHelp, kOnlineLabel, kOnlineHelp, kButtons, kTexts = kButtons + 2 * (kMostRows + kMostFeet) };
std::array<std::string, kTexts> g_texts;
static_assert(kMostRows + kMostFeet <= 8);
constexpr uint32_t LabelText(size_t button) { return kButtons + static_cast<uint32_t>(button) * 2; }

// ---- a screen ----

constexpr uint32_t kSceneNumber = 0x12;    // Game::RecordScene
// Game::GameSceneBase
constexpr uint32_t kStep = 0x1D8, kUi = 0x1F0;
// Game::OpenCloseBase
constexpr uint32_t kOpenState = 0x28, kClosed = 0, kReady = 2;
// Game::SelectMenuUIBase
constexpr uint32_t kUiButtons = 0x58, kLabelIds = 0x10C, kLabelIdSize = 0x1C, kSelected = 0x570, kSelector = 0x574,
                   kNoSelector = 0x10, kClosesItself = 0x578, kPressState = 0x5B4;
enum : uint32_t { kIdle, kPressed };
// Game::BaseChildUI and Game::GeneralButtonUI
constexpr uint32_t kLayout = 0x28, kAnimation = 0xB0;

const Screen* g_next = nullptr;     // to be made when the game makes scene kSceneNumber
bool g_making = false;
std::vector<Button> g_list;
size_t g_all = 0;                   // buttons of the screen that is shown, also those that don't fit
std::map<const Screen*, int32_t> g_places;    // the button that was selected last
std::map<const Screen*, size_t> g_firsts;      // the first button that shows, of more than fit
std::optional<Message> g_waiting;
const Screen* g_backFromOptions = nullptr;     // the game's options were opened from this one

bool g_listKeys = false;            // the game is reading the buttons of a list

uint32_t g_held = 0, g_pressed = 0;
int g_heldFrames = 0;

// ---- a typed line ----

// Reads one character from `text` at `at` and moves on. 0 for bytes that aren't UTF-8.
char32_t NextCharacter(const std::string& text, size_t& at) {
    const auto first = static_cast<uint8_t>(text[at++]);
    if (first < 0x80) return first;
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    if (more == 0) return 0;
    char32_t character = first & (0x3F >> more);
    for (int i = 0; i < more; ++i) {
        if (at >= text.size() || (static_cast<uint8_t>(text[at]) & 0xC0) != 0x80) return 0;
        character = character << 6 | (static_cast<uint8_t>(text[at++]) & 0x3F);
    }
    return character;
}

void AddCharacter(std::string& text, char32_t character) {
    if (character < 0x80) { text += static_cast<char>(character); return; }
    const int more = character < 0x800 ? 1 : character < 0x10000 ? 2 : 3;
    constexpr std::array<uint32_t, 4> kFirst = {0, 0xC0, 0xE0, 0xF0};
    text += static_cast<char>(kFirst[static_cast<size_t>(more)] | character >> (6 * more));
    for (int i = more - 1; i >= 0; --i) text += static_cast<char>(0x80 | (character >> (6 * i) & 0x3F));
}

size_t CountCharacters(const std::string& text) {
    return static_cast<size_t>(std::ranges::count_if(text, [](char c) { return (static_cast<uint8_t>(c) & 0xC0) != 0x80; }));
}

// Adds what was typed since the last frame. True when the text changed.
bool Type(Field& field) {
    const std::string typed = FsInput::TakeText(field.take && field.take(U' ') != 0), before = field.text;
    for (size_t at = 0; at < typed.size();) {
        char32_t character = NextCharacter(typed, at);
        if (character == U'\b') {
            while (!field.text.empty() && (static_cast<uint8_t>(field.text.back()) & 0xC0) == 0x80) field.text.pop_back();
            if (!field.text.empty()) field.text.pop_back();
            continue;
        }
        if (character >= U' ' && character != 0x7F && field.take) character = field.take(character);
        if (character >= U' ' && character != 0x7F && CountCharacters(field.text) < field.most) AddCharacter(field.text, character);
    }
    return field.text != before;
}

} // namespace
std::string parts::WithCursor(const Field& field) { return field.text + (CountCharacters(field.text) >= field.most ? "" : "_"); }
namespace {

// ---- a row that is being typed ----

Field* g_typed = nullptr;        // g_typing, once the row has begun
std::string g_title;             // as the title bar shows it
std::string g_before;            // its text then
int32_t g_typedRow = 0;
bool g_justBegun = false;     // its button is still flashing

void StopTyping(bool keep) {
    Field* field = std::exchange(g_typed, nullptr);
    g_typing = nullptr;
    if (field == nullptr) return;
    if (!keep) field->text = g_before;
    else if (field->done) field->done();
    g_refresh = true;
}

std::string TitleText() {
    const auto& words = g_shown->heading ? g_shown->heading : g_shown->title;
    return words ? words() : "";
}

bool Scrolls() { return g_shown != nullptr && !g_shown->panel && g_all > kMostButtons; }
void ScrollTo(size_t first) {
    if (std::exchange(g_firsts[g_shown], first) != first) g_refresh = true;
}
// Up on the first button that shows, or down on the last one. False at the end of the list, where the game goes round
// to the other end.
bool ScrollPast(bool down) {
    const size_t now = g_firsts[g_shown], next = Scrolled(now, down ? 1 : -1, kMostButtons, g_all);
    if (next != now) {
        ScrollTo(next);
        return true;
    }
    ScrollTo(down ? 0 : g_all - kMostButtons);
    return false;
}

void ReadButtons() {
    g_list = g_shown->buttons ? g_shown->buttons() : std::vector<Button>{};
    if (const Field* field = g_shown->field) {
        std::string label = field->label ? field->label() : "";
        const std::string help = field->help ? field->help() : "";
        if (g_shown->panel) {
            label.erase(label.find_last_not_of(": ") + 1);
            Button line = Info(label, help, WithCursor(*field), field->done);
            line.row.lit = true;
            g_list.insert(g_list.begin(), std::move(line));
        } else {
            g_list.insert(g_list.begin(), {(label.empty() ? "" : label + " ") + WithCursor(*field), help, field->done});
        }
    }
    g_all = g_list.size();
    if (g_shown->panel) {
        g_list = PanelList(std::move(g_list));
    } else if (g_all > kMostButtons) {
        size_t& first = g_firsts[g_shown];
        first = Scrolled(first, 0, kMostButtons, g_all);
        g_list.erase(g_list.begin(), g_list.begin() + static_cast<std::ptrdiff_t>(first));
        g_list.resize(kMostButtons);
    }
    for (size_t i = 0; i < g_list.size(); ++i) {
        g_texts[LabelText(i)] = g_list[i].label;
        g_texts[LabelText(i) + 1] = g_list[i].help;
    }
}

void MoveBy(uint32_t button, float x, float y) {
    const uint32_t place = Memory::Read32(Memory::Read32(button + kLayout) + 0x50) + 0x2C;    // the root pane's
    Memory::WriteFloat32(place, Memory::ReadFloat32(place) + x);
    Memory::WriteFloat32(place + 4, Memory::ReadFloat32(place + 4) + y);
}

// Puts a label on a button that is showing already, the way SelectMenuUIBase::Call_Open does.
void SetLabel(CpuContext* ctx, uint32_t button, const std::string& text) {
    const Stack stack(ctx, 0x20);
    FsGuest::MakeString(ctx, stack.at(0), text);
    Call(ctx, 0x800DC574u, {Memory::Read32(button + kLayout), 0x80435790u, stack.at(0)});    // SetLayoutAdjustText, "t_button_00"
    if ((Memory::Read32(stack.at(0)) >> 31) != 0) FsGuest::Delete(ctx, Memory::Read32(stack.at(8)));
}

// The button at `place`, or the nearest one there is. A panel has places without a button.
int32_t UsablePlace(int32_t place) {
    place = std::clamp(place, 0, std::max(0, static_cast<int32_t>(g_list.size()) - 1));
    if (!g_shown->panel || !g_list[static_cast<size_t>(place)].label.empty()) return place;
    const auto first = std::ranges::find_if(g_list, [](const Button& button) { return !button.label.empty(); });
    return first == g_list.end() ? 0 : static_cast<int32_t>(first - g_list.begin());
}

// Asks for the buttons again and shows them. When their number changed, the screen is made anew.
void ShowButtonsAgain(CpuContext* ctx, uint32_t ui) {
    std::vector<std::string> before, helpBefore;
    for (const Button& button : g_list) {
        before.push_back(button.label);
        helpBefore.push_back(button.help);
    }
    ReadButtons();
    if (g_list.size() != before.size()) {
        g_going = Destination{.screen = g_shown};
        return;
    }
    if (g_shown->panel) {
        if (TitleText() != g_title) {    // the title bar is written when the screen begins
            g_going = Destination{.screen = g_shown};
            return;
        }
        ShowPanel(ctx, ui, g_list);
        const int32_t now = ReadInt(ui + kSelected);    // rows can go
        if (now >= 0 && UsablePlace(now) != now) Call(ctx, 0x801FBA2Cu, {ui, static_cast<uint32_t>(UsablePlace(now)), 1});    // Select
    }
    for (size_t i = 0; i < g_list.size() && !g_shown->panel; ++i)
        if (g_list[i].label != before[i]) SetLabel(ctx, Memory::Read32(ui + kUiButtons + static_cast<uint32_t>(i) * 4), g_list[i].label);
    // The help line only reads its text again when the number is another one.
    constexpr uint32_t kSequence = 0x80817DC4, kHelpShown = 0x41C, kHelpFade = 0x8081CA10;
    const int32_t selected = ReadInt(ui + kSelected);
    if (selected < 0 || selected >= static_cast<int32_t>(g_list.size()) || g_list[static_cast<size_t>(selected)].help == helpBefore[static_cast<size_t>(selected)]) return;
    const uint32_t help = Memory::Read32(ui + kLabelIds + static_cast<uint32_t>(selected) * kLabelIdSize + 4), scenes = Memory::Read32(kSequence);
    if (Memory::Read32(scenes + kHelpShown) != help) return;
    Memory::Write32(scenes + kHelpShown, 0);
    ctx->fpr[1].d = Memory::ReadFloat32(kHelpFade);
    Call(ctx, 0x801EA608u, {scenes, help});    // GameSequenceManager::SetLineHelp
}

void SetShortCut(CpuContext* ctx, uint32_t scene, uint32_t kind) { Call(ctx, 0x80167D50u, {scene, 0, kind}); }    // 1: "Back"
uint32_t MessageWindow(CpuContext* ctx) { return Call(ctx, 0x80212B08u, {}); }    // Game::Gen::GetMesWnd

void ShowMessage(CpuContext* ctx, uint32_t scene) {
    g_waiting = std::exchange(g_toShow, std::nullopt);
    g_texts[kMessage] = g_waiting->text;
    SetShortCut(ctx, scene, 0);
    const Stack stack(ctx, 0x30);
    for (uint32_t i = 0; i < 0x28; i += 4) Memory::Write32(stack.at(i), 0xFFFFFFFFu);    // SStringEnv: nobody in particular
    const uint32_t window = MessageWindow(ctx);
    if (g_waiting->question) Call(ctx, 0x8018B1C4u, {window, 0, kFirstText + kMessage, stack.at(0), 1, 2});    // OneShotYN
    else Call(ctx, 0x8018ADE4u, {window, kFirstText + kMessage, stack.at(0), 1, 2});                           // OneShot
}

// Game::RecordScene::Base_Exec for a screen of ours.
void Run(CpuContext* ctx, uint32_t scene) {
    const Stack stack(ctx);
    const uint32_t ui = Memory::Read32(scene + kUi);
    if (Memory::Read32(scene + kStep) == 0) {
        // The title bar only reads its text again when the number is another one, so two take turns.
        static uint32_t title = kTitle;
        title = title == kTitle ? kOtherTitle : kTitle;
        g_texts[title] = g_title = TitleText();
        Call(ctx, 0x80167C28u, {scene, 1, g_shown->icon, g_shown->colour, kFirstText + title});    // SetTitle
        SetShortCut(ctx, scene, 1);
        Call(ctx, 0x80167D50u, {scene, 1, 0});
        if (g_shown->tabs) {
            constexpr uint32_t kButtonOne = 8, kButtonTwo = 9;    // of GameSceneBase::SEQ_INPUT, whose key or button the prompt shows
            g_texts[kNextTab] = Words("Next tab", "Onglet suivant", "Otra pestaña");
            Call(ctx, 0x80167D7Cu, {scene, kButtonOne, kFirstText + kNextTab});    // SetGuide
            g_texts[kPreviousTab] = Words("Previous tab", "Onglet précédent", "Pestaña anterior");
            Call(ctx, 0x80167D48u, {scene, 1, kButtonTwo, kFirstText + kPreviousTab});    // SetShortCut, on the right
            FsPrompts::FitThird(g_texts[kPreviousTab]);
            Call(ctx, 0x80167D3Cu, {scene, 0});    // SetBackTitleEnable: without "With friends", which takes the same button
        }
        Memory::Write32(scene + kStep, 1);
        return;
    }
    if (Memory::Read32(scene + kStep) == 1) {
        Call(ctx, 0x8016C604u, {ui});    // OpenCloseBase::Open
        if (g_shown->panel) ShowPanel(ctx, ui, g_list);
        const int32_t place = g_places[g_shown];
        Memory::Write32(ui + kSelected, static_cast<uint32_t>(UsablePlace(place)));
        Memory::Write32(scene + kStep, 2);
        return;
    }
    const uint32_t open = Memory::Read32(ui + kOpenState);
    FsOriginalOptions::EachFrame(ctx);
    if (open == kClosed && g_going) {
        if (FsOriginalOptions::Saving(ctx, scene)) return;
        const Destination going = *std::exchange(g_going, std::nullopt);
        g_next = going.screen;
        if (going.screen == nullptr && going.scene == kFreePlay) Call(ctx, 0x8020CC4Cu, {1});    // SetGameModeType, as the main menu does
        Call(ctx, 0x80167A78u, {scene, going.screen != nullptr ? kSceneNumber : going.scene, going.forward});    // ChangeScene
        return;
    }
    if (g_shown->each && !g_going) g_shown->each();
    if (!g_going && !Speaks()) FsInvitation::OnScreen(*g_shown);
    if (open != kReady) return;
    if (Speaks()) {
        HideBar();
    } else if (Scrolls() && !g_going) {
        constexpr float kBeside = 197.0f, kMiddle = 249.0f, kHalf = 135.0f;    // the buttons are 46 apart
        ShowBar({kBeside, kMiddle + g_shown->lower - kHalf, kMiddle + g_shown->lower + kHalf}, g_firsts[g_shown], kMostButtons, g_all);
    }
    if (g_shown->field != nullptr && !g_waiting && !g_going && Type(*g_shown->field)) {
        g_refresh = true;
        if (ReadInt(ui + kSelected) != 0 && Memory::Read32(ui + kPressState) != kPressed)
            Call(ctx, 0x801FBA2Cu, {ui, 0, 1});    // SelectMenuUIBase::Select, with its sound
    }

    const int32_t selected = ReadInt(ui + kSelected);
    const bool pressed = Memory::Read32(ui + kPressState) == kPressed;
    if (g_typing != nullptr && g_typing != g_typed && !g_waiting) {
        Field* next = g_typing;
        StopTyping(true);
        g_typing = g_typed = next;
        g_before = next->text;
        g_typedRow = selected >= 0 ? selected : std::max(0, g_places[g_shown]);
        g_places[g_shown] = g_typedRow;
        g_refresh = true;
    } else if (g_typed != nullptr && !g_waiting) {
        if (Type(*g_typed)) g_refresh = true;
        if (!pressed && selected >= 0 && selected != g_typedRow) StopTyping(true);
    }
    if (g_waiting) {
        const uint32_t window = MessageWindow(ctx);
        if (Memory::Read32(window + 0x38) != 1) return;    // still open
        const bool yes = Memory::Read32(window + 0x2C0) == 0;
        SetShortCut(ctx, scene, 1);
        const Message message = *std::exchange(g_waiting, std::nullopt);
        if (message.then) message.then(yes);
    } else if (pressed && selected >= 0 && selected < static_cast<int32_t>(g_list.size())) {
        // A line takes letters from the press on, not only after the flash of the button.
        if (Field* field = g_list[static_cast<size_t>(selected)].row.types; field != nullptr && field != g_typed) {
            g_typing = field;
            g_justBegun = true;
        }
        const uint32_t animation = Memory::Read32(Memory::Read32(ui + kUiButtons + static_cast<uint32_t>(selected) * 4) + kAnimation);
        if (animation != 0 && animation != 2) return;    // the button is still flashing
        g_places[g_shown] = selected;
        const Button button = g_list[static_cast<size_t>(selected)];    // a copy: it may ask for the buttons again
        const bool begun = std::exchange(g_justBegun, false), typed = g_typed != nullptr && !begun;
        if (typed) StopTyping(true);
        if (begun || (typed && selected == g_typedRow)) {}    // Enter ends the line
        else if (button.chosen) button.chosen();
        else if (button.change) button.change(0);
    } else if (pressed) {
        if (g_typed != nullptr) StopTyping(false);
        else g_shown->back ? g_shown->back() : Back();
        if (!g_going) {    // it stays after all; no button is selected now
            Memory::Write32(ui + kSelected, static_cast<uint32_t>(std::max(0, g_places[g_shown])));
        }
    }
    if (!pressed && !g_waiting && !g_going && selected >= 0 && selected < static_cast<int32_t>(g_list.size()) && (g_pressed & (kLeft | kRight)) != 0) {
        if (const auto change = g_list[static_cast<size_t>(selected)].change) {
            change((g_pressed & kLeft) != 0 ? -1 : 1);
            Call(ctx, 0x801FBA2Cu, {ui, static_cast<uint32_t>(selected), 1});    // Select, for its sound
            g_refresh = true;
        } else if (Scrolls()) {    // as far as fits at once
            ScrollTo(Scrolled(g_firsts[g_shown], (g_pressed & kLeft) != 0 ? -static_cast<int>(kMostButtons) : static_cast<int>(kMostButtons), kMostButtons, g_all));
            Call(ctx, 0x801FBA2Cu, {ui, static_cast<uint32_t>(selected), 1});
            g_refresh = true;
        }
    }
    if (g_shown->tabs && !pressed && !g_waiting && !g_going) {
        const Screen* clicked = TakeClickedTab();
        const Screen* other = clicked != nullptr ? clicked : (g_pressed & kNext) != 0 ? OtherTab(1) : (g_pressed & kPrevious) != 0 ? OtherTab(-1) : nullptr;
        if (other != nullptr && other != g_shown) {    // the same buttons, with other texts
            g_places[g_shown] = std::max(0, selected);
            g_shown = other;
            ReadButtons();
            ShowPanel(ctx, ui, g_list);
            Memory::Write32(Memory::Read32(0x80817DC4u) + 0x41C, 0);    // so that the help line reads its text again
            Call(ctx, 0x801FBA2Cu, {ui, static_cast<uint32_t>(UsablePlace(0)), 1});    // Select, with its sound and help line
        }
    }
    if (g_toShow) {
        // Without a press, as when a room closes by itself, the buttons behind the message would still take the mouse and
        // keys: a click on "No" over one of them counted as a press of A, which is "Yes". Rollback below undoes this.
        Memory::Write32(ui + kPressState, kPressed);
        ShowMessage(ctx, scene);
        return;
    }
    if ((pressed || std::exchange(g_refresh, false)) && !g_going) ShowButtonsAgain(ctx, ui);
    if (g_going) {
        if (g_going->screen == g_shown) {
            if (!g_going->forward) g_places[g_shown] = std::max(0, ReadInt(ui + kSelected));
        } else if (g_going->screen != nullptr && g_going->forward) {
            g_places[g_going->screen] = static_cast<int32_t>(g_going->screen->first);
            g_firsts[g_going->screen] = 0;
        }
        if (g_shown->tabs) {
            Call(ctx, 0x80167D7Cu, {scene, 0xB, 0xFFFFFFFFu});    // SetGuide: none
            Call(ctx, 0x80167D50u, {scene, 1, 0});
            Call(ctx, 0x80167D3Cu, {scene, 1});
        }
        Call(ctx, 0x8016C648u, {ui});    // OpenCloseBase::Close
    } else if (pressed) {
        Call(ctx, 0x801FBD1Cu, {ui});    // SelectMenuUIBase::Rollback: ready for the next press
    }
}

// ---- the sixth round button ----

// Game::TopMenuUI
constexpr uint32_t kFifthButton = 0x70, kSceneLayout = 0x74, kColumn = 0x7C, kRow = 0x80;
constexpr uint32_t kRoundRow = 2, kFifth = 4, kOptionsColumn = 3;
constexpr uint32_t kFifthLine = 0x80425FF8u + kFifth * 0x14, kLineSize = 0x14;    // picture, label, result, two helps
constexpr uint32_t kNoResult = 0xFFFFFFFFu;    // the game then goes back to its rules screen, and we change where to

// The button "Nintendo WFC", at the right in the second row, becomes "Play Online" when there is a screen for that.
constexpr uint32_t kOnlineColumn = 1, kOnlineRow = 1, kOnlineLine = 0x80425FA8u + (kOnlineColumn * 2 + kOnlineRow) * kLineSize;
constexpr uint32_t kLastResult = 0x8081CA80u - 0x6F34u;    // the button that the main menu selects when it opens

uint32_t g_topMenu = 0;       // the object that has our button
uint32_t g_without = 0;       // the round button without a place
bool g_ours = false;          // ours has the fifth's place
const Screen* g_chosen = nullptr;    // what the button that was pressed opens, while the main menu closes
enum class Entry { None, Round, Online } g_cameFrom = Entry::None;    // select it when the main menu opens
bool g_keys = false;          // the game is reading its buttons
const Screen* g_uninvited = nullptr;    // see OpenFromMainMenu
int g_presses = 0;            // frames of OK that it still has
std::array<uint32_t, kLineSize / 4> g_otherLine{};

void SwapPlace(uint32_t ui) {
    const uint32_t button = Memory::Read32(ui + kFifthButton);
    Memory::Write32(ui + kFifthButton, g_without);
    g_without = button;
    for (uint32_t i = 0; i < g_otherLine.size(); ++i) {
        const uint32_t word = Memory::Read32(kFifthLine + i * 4);
        Memory::Write32(kFifthLine + i * 4, g_otherLine[i]);
        g_otherLine[i] = word;
    }
    g_ours = !g_ours;
}

bool HasRoundButton(uint32_t ui) { return g_topMenu == ui && g_without != 0; }
bool FifthSelected(uint32_t ui) { return Memory::Read32(ui + kRow) == kRoundRow && Memory::Read32(ui + kColumn) == kFifth; }

void SelectOther(CpuContext* ctx, uint32_t ui) {
    static const auto select = NextTranslation(0x8018167Cu);
    if (FifthSelected(ui)) Call(ctx, 0x8016CCB0u, {Memory::Read32(ui + kFifthButton)});    // GeneralButtonUI::Deactivate
    SwapPlace(ui);
    ctx->gpr[3] = ui;
    ctx->gpr[4] = kFifth;
    ctx->gpr[5] = kRoundRow;
    ctx->gpr[6] = 1;
    (*select)(ctx);
}

// The game's own Suit Yourself card, from the player's disc, as a texture in the game's memory. 0 without it.
uint32_t CardTexture(CpuContext* ctx) {
    constexpr int kSize = 128;
    constexpr uint32_t kBytes = kSize * kSize * 4, kRgba8 = 6;
    static uint32_t texture = 0;
    static bool tried = false;
    if (std::exchange(tried, true)) return texture;
    std::ifstream file(RuntimeConfigFile::ResolvedDvdRoot() / "files" / "game" / "game_board.cmpres", std::ios::binary);
    const FsIconArt::Picture card = FsCardPicture::SuitYourself({std::istreambuf_iterator<char>(file), {}});
    if (card.width == 0) return 0;
    const int side = std::max(card.width, card.height);
    FsIconArt::Picture square(side, side);
    FsIconArt::Place(square, card, (side - card.width) / 2, (side - card.height) / 2);
    const FsIconArt::Picture small = FsCardPicture::Shrink(square, kSize);
    const uint32_t memory = Call(ctx, 0x8000D474u, {kBytes + 0x20});    // Memory::memalign32
    if (memory == 0) return 0;
    // Tiles of 4 by 4, first their alpha and red, then their green and blue.
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const uint8_t* pixel = &small.rgba[static_cast<size_t>(y * kSize + x) * 4];
            const uint32_t at = memory + static_cast<uint32_t>((y / 4 * (kSize / 4) + x / 4) * 64 + (y % 4 * 4 + x % 4) * 2);
            Memory::Write8(at, pixel[3]);
            Memory::Write8(at + 1, pixel[0]);
            Memory::Write8(at + 32, pixel[1]);
            Memory::Write8(at + 33, pixel[2]);
        }
    }
    Call(ctx, 0x802AECF0u, {memory + kBytes, memory, kSize, kSize, kRgba8, 0, 0, 0});    // GXInitTexObj
    return texture = memory + kBytes;
}

void MakeRoundButton(CpuContext* ctx, uint32_t ui, uint32_t resources) {
    const Stack stack(ctx);
    const uint32_t button = Call(ctx, 0x80009ACCu, {0x17C});    // Task::Heap's operator new
    if (button == 0) return;
    const uint32_t layoutName = Memory::Read32(0x8081CA80u - 0x6F38u);          // "ui_menu_14_00b"
    Call(ctx, 0x80180D94u, {button, ui, resources, layoutName});                // TopMenuButton's constructor
    CallVirtual(ctx, button, 0x18, Memory::Read32(ui + kSceneLayout), Memory::Read32(0x8047A400u + kFifth * 4));    // Link, "n_b_08"
    const uint32_t layout = Memory::Read32(button + kLayout);
    for (uint32_t i = 0; i < 9; ++i) {
        const uint32_t name = Memory::Read32(0x8047A414u + i * 4);
        constexpr uint32_t kShown = 4;    // "p_icon_12"
        Call(ctx, 0x8006F854u, {layout, name, i == kShown});    // Scene::Layout::Obj::SetVisible
        if (i != kShown) continue;
        const uint32_t texture = CardTexture(ctx), pane = Call(ctx, 0x8006EB44u, {layout, name});
        if (texture == 0 || pane == 0) continue;
        // The button's animations also set the picture, on the material of this name. So ours gets another name.
        constexpr uint32_t kMaterial = 0x28, kMaterialName = 0x44;
        Memory::Write8(Memory::Read32(pane + kMaterial) + kMaterialName, 'x');
        Call(ctx, 0x800DD638u, {pane, texture});    // SetLayoutPlayerPicture
    }
    // The game's are 86 apart, with the third in the middle.
    for (uint32_t i = 0; i < 5; ++i) MoveBy(Memory::Read32(ui + 0x60 + i * 4), -43.0f, 0.0f);
    MoveBy(button, 43.0f, 0.0f);
    g_topMenu = ui;
    g_without = button;
}
} // namespace

// ---- what others use ----

void Open(const Screen& screen) { g_going = Destination{.screen = &screen, .forward = true}; }
void Leave(uint32_t scene, bool forward) { g_going = Destination{.scene = scene, .forward = forward}; }
void Back() { g_going = Destination{.screen = g_shown != nullptr ? g_shown->parent : nullptr}; }
void BackTo(const Screen& screen) { g_going = Destination{.screen = &screen}; }
void Say(std::string text, std::function<void()> then) {
    g_toShow = Message{false, std::move(text), [then = std::move(then)](bool) { if (then) then(); }};
}
void Ask(std::string text, std::function<void(bool yes)> then) {
    g_toShow = Message{true, std::move(text), std::move(then)};
}
bool Speaks() { return g_waiting || g_toShow; }
void Refresh() { g_refresh = true; }
void OpenFromMainMenu(const Screen* screen) { g_uninvited = screen; }
uint32_t Buttons() { return g_presses > 0 ? (--g_presses, kOk) : 0; }

uint32_t parts::Pressed() { return g_pressed; }
void NoteButtons(uint32_t held) {
    constexpr int kFirst = 18, kThen = 5;    // frames until a button that is held counts again
    g_heldFrames = held != 0 && held == g_held ? g_heldFrames + 1 : 0;
    const bool again = g_heldFrames >= kFirst && (g_heldFrames - kFirst) % kThen == 0;
    g_pressed = (held & ~g_held) | (again ? held & (kUp | kDown | kLeft | kRight) : 0);
    g_held = held;
}

std::string Words(const char* english, const char* french, const char* spanish) {
    const std::string language = FsGuest::Language();
    if (language == "fr" && french != nullptr) return french;
    if (language == "es" && spanish != nullptr) return spanish;
    return english;
}

const std::string* FindText(uint32_t message) {
    if (const std::string* text = FsPrompts::FindText(message)) return text;
    return message >= kFirstText && message - kFirstText < g_texts.size() ? &g_texts[message - kFirstText] : nullptr;
}

uint32_t RoundButtonWithoutPlace(uint32_t topMenu) { return HasRoundButton(topMenu) ? g_without : 0; }
void SelectRoundButtonWithoutPlace(CpuContext* ctx, uint32_t topMenu) {
    const Stack stack(ctx);
    if (!HasRoundButton(topMenu)) return;
    // The game takes the light off the button at its place, which is another one after the swap if that is selected.
    SelectOther(ctx, topMenu);
}
bool TakeBar(uint32_t ui) {
    if (!Scrolls() || Memory::Read32(ui + kPressState) == kPressed) return false;
    const auto first = DragBar();
    if (first) ScrollTo(*first);
    return first.has_value();
}
bool OpensOwnScreen() { return g_next != nullptr; }

// ---- where the game comes by ----

// Game::GameSceneBase::ChangeScene(scene, bool): this scene ends, and another is made.
extern "C" void FS_LeaveScene(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80167A78u);
    if (ctx->gpr[4] == kOptions && g_shown != nullptr) {
        g_backFromOptions = g_shown;
    } else if (const Screen* screen = std::exchange(g_backFromOptions, nullptr); screen != nullptr && ctx->gpr[4] == kMainMenu) {
        g_next = screen;
        ctx->gpr[4] = kSceneNumber;
    }
    if (const Screen* screen = std::exchange(g_chosen, nullptr)) {
        g_next = screen;
        g_places[g_next] = static_cast<int32_t>(g_next->first);
        g_firsts[g_next] = 0;
        g_cameFrom = screen == &FsOwnScreens::OwnMenu() ? Entry::Round : screen == FsOwnScreens::PlayOnline() ? Entry::Online : Entry::None;
        ctx->gpr[4] = kSceneNumber;
        ctx->gpr[5] = 1;
    }
    if (const Screen* screen = FsPartyJoin::Instead(ctx->gpr[4])) {
        // The way from the title to the menus is a flight of the camera, which belongs to the game's scene.
        const bool flight = ctx->gpr[5] != 0;
        g_next = screen;
        if (!flight) ctx->gpr[4] = kSceneNumber;
        (*next)(ctx);
        if (flight) Memory::Write32(Memory::Read32(0x80817DC4u) + 0x2A8u, kSceneNumber);
        return;
    }
    ctx->gpr[4] = FsMatchSetup::LeavingFor(ctx->gpr[4]);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0167A78, FS_LeaveScene, "FS_LeaveScene");

// Game::GameSequenceManager::CreateScene
extern "C" void FS_CreateScene(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801E8EDCu);
    const uint32_t number = FsTestPlay::MenuOpens(Replay::MenuOpens(Memory::Read32(ctx->gpr[3] + 0x2A8u)));
    Memory::Write32(ctx->gpr[3] + 0x2A8u, number);
    if (number == kSceneNumber && g_next == nullptr) g_next = &FsStatisticsPage::Records();    // the game wants its own list
    CustomBoards::MenuOpens(number);
    g_shown = number == kSceneNumber ? std::exchange(g_next, nullptr) : nullptr;
    g_next = nullptr;
    g_going.reset();
    g_toShow.reset();
    g_waiting.reset();
    g_refresh = false;
    g_typing = g_typed = nullptr;
    g_justBegun = false;
    if (g_shown != nullptr) ReadButtons();
    g_making = g_shown != nullptr;
    (*next)(ctx);
    g_making = false;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01E8EDC, FS_CreateScene, "FS_CreateScene");

// Game::SelectMenuUIBase::Init(count, dialog, layout, buttons, directions, animation, resources). A line of `buttons`
// is {button layout, pane, -1, label, help}.
extern "C" void FS_SelectMenuInit(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801FA9B4u);
    ForgetPanel();
    if (!g_making) { (*next)(ctx); return; }
    constexpr uint32_t kLine = 0x14;
    constexpr std::array<float, 3> kPaneY = {49.0f, -9.0f, -67.0f};    // of the three panes for buttons
    const uint32_t ui = ctx->gpr[3], original = ctx->gpr[7], count = static_cast<uint32_t>(g_list.size());
    {
        const Stack stack(ctx, kLine * static_cast<uint32_t>(kMostRows + kMostFeet));
        std::array<uint32_t, 8> arguments;    // GetPanelNames calls the game, which uses the same registers
        for (uint32_t i = 0; i < arguments.size(); ++i) arguments[i] = ctx->gpr[3 + i];
        const PanelNames names = g_shown->panel ? GetPanelNames(ctx) : PanelNames{};
        for (uint32_t i = 0; i < arguments.size(); ++i) ctx->gpr[3 + i] = arguments[i];
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t line = stack.at(i * kLine), from = original + i % 3 * kLine;
            const bool row = i < kMostRows;    // also one that has nothing in it yet
            Memory::Write32(line, !g_shown->panel ? Memory::Read32(from) : row ? names.row : names.foot);
            Memory::Write32(line + 4, g_shown->panel ? names.anchor : Memory::Read32(from + 4));
            Memory::Write32(line + 8, 0xFFFFFFFFu);
            Memory::Write32(line + 12, kFirstText + LabelText(i));
            Memory::Write32(line + 16, g_list[i].help.empty() && !g_shown->panel && !Scrolls() ? 0xFFFFFFFFu : kFirstText + LabelText(i) + 1);
        }
        ctx->gpr[4] = count;
        ctx->gpr[7] = stack.at(0);
        if (g_shown->panel) ctx->gpr[6] = names.scene;
        (*next)(ctx);
    }
    if (g_shown->panel) {
        MakePanel(ctx, ui);
        return;
    }
    const float apart = count <= 4 ? 58.0f : count == 5 ? 52.0f : 46.0f;
    const float top = -9.0f - g_shown->lower + apart * (static_cast<float>(count) - 1.0f) / 2.0f;
    for (uint32_t i = 0; i < count; ++i)
        MoveBy(Memory::Read32(ui + kUiButtons + i * 4), 0.0f, top - apart * static_cast<float>(i) - kPaneY[i % 3]);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01FA9B4, FS_SelectMenuInit, "FS_SelectMenuInit");

// Game::SelectMenuUIBase::Exec_Active: reads the buttons of whatever controls the menu, and calls Select.
extern "C" void FS_SelectMenuExec(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801FBE10u);
    g_listKeys = true;
    (*next)(ctx);
    g_listKeys = false;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01FBE10, FS_SelectMenuExec, "FS_SelectMenuExec");

// Game::SelectMenuUIBase::Select(button, sound)
extern "C" void FS_SelectMenuSelect(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801FBA2Cu);
    if (g_listKeys && Scrolls()) {
        constexpr int32_t kLast = static_cast<int32_t>(kMostButtons) - 1;
        const int32_t from = ReadInt(ctx->gpr[3] + kSelected), to = static_cast<int32_t>(ctx->gpr[4]);
        // The game goes round its six. Here the list moves instead, and the same button stays selected.
        if (((from == kLast && to == 0) || (from == 0 && to == kLast)) && ScrollPast(to == 0)) ctx->gpr[4] = static_cast<uint32_t>(from);
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01FBA2C, FS_SelectMenuSelect, "FS_SelectMenuSelect");

// Game::RecordScene::Base_Exec
extern "C" void FS_RecordSceneExec(CpuContext* ctx) {
    static const auto next = NextTranslation(0x8022EFB4u);
    const uint32_t scene = ctx->gpr[3];
    if (g_shown == nullptr) { (*next)(ctx); return; }
    const uint32_t ui = Memory::Read32(scene + kUi);
    if (Memory::Read32(scene + kStep) == 0) {
        Memory::Write32(ui + kSelector, kNoSelector);    // the game doesn't remember our button as its own
        Memory::Write8(ui + kClosesItself, 0);           // a press is ours to answer
    }
    Run(ctx, scene);
}
REGISTER_NATIVE_WRAPPER_AS(0xF022EFB4, FS_RecordSceneExec, "FS_RecordSceneExec");

// Game::TopMenuUI's constructor (this, parent, resources)
extern "C" void FS_TopMenuMade(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80180E84u);
    const uint32_t ui = ctx->gpr[3], resources = ctx->gpr[5];
    if (g_ours) {    // the last main menu is gone; only the table is left to put right
        for (uint32_t i = 0; i < g_otherLine.size(); ++i) Memory::Write32(kFifthLine + i * 4, g_otherLine[i]);
        g_ours = false;
    }
    g_topMenu = g_without = 0;
    g_texts[kRoundLabel] = "Suit Yourself";
    g_texts[kRoundHelp] = FsOwnScreens::OwnMenuHelp();
    g_otherLine = {4, kFirstText + kRoundLabel, kNoResult, kFirstText + kRoundHelp, kFirstText + kRoundHelp};
    if (FsOwnScreens::PlayOnline() != nullptr) {
        g_texts[kOnlineLabel] = Words("Play Online", "Jouer en ligne", "Jugar en línea");
        g_texts[kOnlineHelp] = Words("Play Online: Find a public room, or play with friends in your own.",
                                     "Jouer en ligne : trouvez une salle publique ou jouez entre amis dans la vôtre.",
                                     "Jugar en línea: busca una sala pública o juega con amigos en la tuya.");
        const std::array<uint32_t, 4> line = {kFirstText + kOnlineLabel, kNoResult, kFirstText + kOnlineHelp, kFirstText + kOnlineHelp};
        for (uint32_t i = 0; i < line.size(); ++i) Memory::Write32(kOnlineLine + 4 + i * 4, line[i]);    // the picture stays
    }
    (*next)(ctx);
    MakeRoundButton(ctx, ui, resources);
    ctx->gpr[3] = ui;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0180E84, FS_TopMenuMade, "FS_TopMenuMade");

// Game::TopMenuUI::Call_Open: shows the buttons, and selects the one that was chosen last.
extern "C" void FS_TopMenuOpen(CpuContext* ctx) {
    static const auto next = NextTranslation(0x8018128Cu);
    const uint32_t ui = ctx->gpr[3];
    const Entry cameFrom = std::exchange(g_cameFrom, Entry::None);
    // The game keeps kNoResult after Back too. It would then find our button by it.
    if (Memory::Read32(kLastResult) == kNoResult) Memory::Write32(kLastResult, kNoResult - 2);
    (*next)(ctx);
    if (cameFrom == Entry::Online) {
        Memory::Write32(ui + kColumn, kOnlineColumn);
        Memory::Write32(ui + kRow, kOnlineRow);
    }
    if (!HasRoundButton(ui)) return;
    {
        const Stack stack(ctx);
        Call(ctx, 0x8016CAD0u, {g_without});    // GeneralButtonUI::Open
    }
    if (cameFrom != Entry::Round) return;
    if (!g_ours) SwapPlace(ui);
    Memory::Write32(ui + kColumn, kFifth);
    Memory::Write32(ui + kRow, kRoundRow);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018128C, FS_TopMenuOpen, "FS_TopMenuOpen");

// Game::TopMenuUI::Exec_Active: reads the buttons and calls Select.
extern "C" void FS_TopMenuExec(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80181934u);
    const uint32_t ui = ctx->gpr[3];
    g_keys = true;
    (*next)(ctx);
    g_keys = false;
    static int frames = 0;
    if (g_uninvited == nullptr || FsOwnScreens::PlayOnline() == nullptr) {
        frames = 0;
        return;
    }
    // Chosen as a player would, so that everything looks and sounds as always.
    constexpr int kEvery = 30, kHeld = 3;
    if (Memory::Read32(ui + kColumn) != kOnlineColumn || Memory::Read32(ui + kRow) != kOnlineRow) {
        const Stack stack(ctx);
        Call(ctx, 0x8018167Cu, {ui, kOnlineColumn, kOnlineRow, 1});
        frames = 0;
    } else if (++frames % kEvery == kEvery / 2) {
        g_presses = kHeld;
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF0181934, FS_TopMenuExec, "FS_TopMenuExec");

// Game::TopMenuUI::Select(column, row, bool)
extern "C" void FS_TopMenuSelect(CpuContext* ctx) {
    static const auto next = NextTranslation(0x8018167Cu);
    const uint32_t ui = ctx->gpr[3], column = ctx->gpr[4], row = ctx->gpr[5];
    if (HasRoundButton(ui) && g_keys && row == kRoundRow && Memory::Read32(ui + kRow) == kRoundRow) {
        // The game goes round its five; ours comes between the fifth and the first.
        const uint32_t from = Memory::Read32(ui + kColumn);
        const bool toOurs = !g_ours && ((from == kFifth && column == 0) || (from == 0 && column == kFifth));
        const bool toFifth = g_ours && from == kFifth && column == kFifth - 1;
        if (toOurs || toFifth) {
            SelectRoundButtonWithoutPlace(ctx, ui);
            return;
        }
    }
    (*next)(ctx);
    if (HasRoundButton(ui) && g_ours && !FifthSelected(ui)) SwapPlace(ui);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018167C, FS_TopMenuSelect, "FS_TopMenuSelect");

// Game::TopMenuUI::Call_Close: a button was chosen, or Back.
extern "C" void FS_TopMenuClose(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80181474u);
    const uint32_t ui = ctx->gpr[3];
    const bool online = Memory::Read32(ui + kColumn) == kOnlineColumn && Memory::Read32(ui + kRow) == kOnlineRow;
    const bool options = Memory::Read32(ui + kRow) == kRoundRow && Memory::Read32(ui + kColumn) == kOptionsColumn;
    g_chosen = HasRoundButton(ui) && g_ours && FifthSelected(ui) ? &FsOwnScreens::OwnMenu()
               : online && g_uninvited != nullptr                   ? std::exchange(g_uninvited, nullptr)
               : online                                             ? FsOwnScreens::PlayOnline()
               : options                                            ? &FsOwnScreens::Options()
                                                                    : nullptr;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0181474, FS_TopMenuClose, "FS_TopMenuClose");

} // namespace FsGameMenu
