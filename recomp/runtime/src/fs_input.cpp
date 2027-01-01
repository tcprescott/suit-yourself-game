#include "fs_input.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <toml.hpp>

#include "fs_menu.h"
#include "fs_quick_chat.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace aurora::gamepad {
bool get_mouse_pointer(float* x, float* y) noexcept;
}

// Named, because the runtime is compiled several files at a time and their unnamed namespaces are shared.
namespace FsInput {
namespace {
struct Action {
    const char* name;     // in Config.toml
    const char* label;    // in the menu bar (F10)
    uint32_t button;      // WPAD button bit
    std::vector<const char*> defaults;
    std::vector<const char*> pad;         // the defaults on a game controller; the first is the one to show
    std::vector<const char*> before{};    // the defaults of the first version, if they were others
};

// Not a button of the Wii Remote: "With friends", "Play alone" and "Back to title screen", which take 1 and B
// together there.
constexpr uint32_t kFriends = 0x10000;

const std::array<Action, 12> kActions = {{
    {"up", "Up", 0x0008, {"Up", "W"}, {"Pad Up", "Pad Stick Up"}},
    {"down", "Down", 0x0004, {"Down", "S"}, {"Pad Down", "Pad Stick Down"}},
    {"left", "Left", 0x0001, {"Left", "A"}, {"Pad Left", "Pad Stick Left"}},
    {"right", "Right", 0x0002, {"Right", "D"}, {"Pad Right", "Pad Stick Right"}},
    {"a", "OK, roll the die (A)", 0x0800, {"Return", "Space", "Z", "Keypad Enter", "Mouse Left"}, {"Pad A"}},
    {"b", "Back (B)", kB, {"Escape", "Backspace", "X", "Mouse Right", "Mouse 4"}, {"Pad B"},
        {"Escape", "Backspace", "X", "Mouse Right"}},
    {"one", "Next shop (1)", kOne, {"E"}, {"Pad RB"}},
    {"two", "Previous shop (2)", 0x0100, {"Q"}, {"Pad LB"}},
    {"minus", "View board, take off (-)", kMinus, {"Tab", "Mouse Middle"}, {"Pad Back"}},
    {"plus", "Rules, stock info, edit data (+)", kPlus, {"R"}, {"Pad X", "Pad Start"}, {"F"}},
    {"friends", "With friends, play alone, to the title", kFriends, {"F"}, {"Pad Y"}},
    {"phone_code", "Show or hide the code for phones", kPhoneCode, {"C"}, {}},
}};
constexpr size_t kActionA = 4, kActionFriends = 10;
constexpr int kPatience = 60;    // frames a screen gets to select what the mouse is over
constexpr int kRest = 4;         // frames without moving that count as stopping

// Keys are scancodes, so WASD stays in the same place on every keyboard layout. Mouse buttons follow them.
constexpr int kMouse = SDL_SCANCODE_COUNT;
constexpr int kPad = kMouse + 6;
constexpr std::array<const char*, 6> kMouseNames = {"", "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse 4", "Mouse 5"};

// Buttons of a game controller follow the mouse's, in SDL's order and by Xbox's names for them, and then the left
// stick and the triggers, which count as buttons here.
constexpr std::array<const char*, 21> kPadNames = {
    "Pad A", "Pad B", "Pad X", "Pad Y", "Pad Back", "Pad Guide", "Pad Start", "Pad LS", "Pad RS", "Pad LB", "Pad RB",
    "Pad Up", "Pad Down", "Pad Left", "Pad Right",
    "Pad Stick Up", "Pad Stick Down", "Pad Stick Left", "Pad Stick Right", "Pad LT", "Pad RT"};
constexpr int kPadButtons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1, kStick = kPadButtons, kTriggers = kStick + 4;
static_assert(kTriggers + 2 == static_cast<int>(kPadNames.size()));
constexpr int kInputs = kPad + static_cast<int>(kPadNames.size());

// Keys and mouse buttons are in one section of Config.toml and those of a controller in another, so a file from
// before controllers worked gets their defaults.
struct Group { const char* section; bool pad; };
constexpr std::array<Group, 2> kGroups = {{{"keys", false}, {"controller_buttons", true}}};
constexpr bool IsPad(int input) { return input >= kPad; }
constexpr bool IsMouse(int input) { return input >= kMouse && input < kPad; }
constexpr Device DeviceOf(int input) { return IsPad(input) ? Device::Pad : IsMouse(input) ? Device::Mouse : Device::Keyboard; }

std::array<std::vector<int>, kActions.size()> g_keys;
bool g_loaded = false;
int g_capture = -1;   // the action waiting for a new key

std::array<bool, kInputs> g_down{};
// An input is down while any connected controller holds it.
struct PadState {
    std::array<bool, kPadNames.size()> held{};     // as the controller says
    std::array<bool, kPadNames.size()> down{};     // of those, the ones pressed while the game was listening
    float x = 0.0f, y = 0.0f;                      // the left stick, y down
    uint32_t tapped = 0;                           // as g_tapped, of this one alone
    uint32_t buttons = 0;                          // what it pressed in this frame
};
std::map<SDL_JoystickID, PadState> g_pads;
SDL_JoystickID g_lastPad = 0;
uint32_t g_ownButtons = 0;   // what the keyboard and mouse pressed in this frame
SDL_GamepadType g_padType = SDL_GAMEPAD_TYPE_STANDARD;    // of the one used last
uint64_t g_settingsDrawn = 0;    // when, in SDL_GetTicks
uint64_t g_captureEnds = 0;      // for one that a screen of the game started, or 0
std::function<bool()> g_atNextPress;
bool g_phoneCode = false;    // its key was pressed
uint32_t g_tapped = 0;       // pressed on the keyboard or mouse since the last frame, even if already released

// A left click travels: event, then one frame in which the screen selects what is under it, then A.
enum class Click { None, New, Offered };
Click g_click = Click::None;
int g_clickAge = 0;
bool g_clickTaken = false;   // a screen took the last click for itself
bool g_clickHeld = false;    // A was sent for this click and the button is still down
bool g_moved = false;
int g_still = 0;             // frames since the mouse moved
bool g_active = false;
Over g_over = Over::Unknown;
float g_wheel = 0.0f;        // turned since the last frame
int g_frameWheel = 0;        // steps this frame's screen may use
std::deque<uint32_t> g_presses;    // buttons still to press for the wheel
bool g_pressGap = false;           // let go for a frame between two of them
int g_tapFrom = -1;                // what was selected at the last Tap, and how many frames ago that was
int g_tapAge = 0;
struct Digit { int value, age; };
std::deque<Digit> g_digits;
uint32_t g_frame = 0;
std::string g_text;                // typed since the last TakeText
int g_textFrames = 0;              // how long keys still write
bool g_textSpace = false;
Device g_device = Device::Keyboard;
float g_travel = 0.0f;             // how far the mouse went since the keyboard was used, in window units
constexpr float kNudge = 12.0f;    // less than this is a bump of the desk, not a change of device
uint32_t g_keysVersion = 0;
bool g_friends = false;            // the shortcut kFriends is on screen

std::string KeyName(int input) {
    if (IsPad(input)) return kPadNames[input - kPad];
    if (IsMouse(input)) return kMouseNames[input - kMouse];
    return SDL_GetScancodeName(static_cast<SDL_Scancode>(input));
}

int FindKey(const std::string& name) {
    for (size_t i = 1; i < kMouseNames.size(); ++i)
        if (SDL_strcasecmp(name.c_str(), kMouseNames[i]) == 0) return kMouse + static_cast<int>(i);
    for (size_t i = 0; i < kPadNames.size(); ++i)
        if (SDL_strcasecmp(name.c_str(), kPadNames[i]) == 0) return kPad + static_cast<int>(i);
    return SDL_GetScancodeFromName(name.c_str());
}

std::vector<int> FindKeys(const std::vector<const char*>& names) {
    std::vector<int> keys;
    for (const char* name : names) keys.push_back(FindKey(name));
    return keys;
}

// The defaults, without the keys that the player gave to something else.
std::vector<int> FreeDefaults(size_t action, const Group& group) {
    std::vector<int> keys = FindKeys(group.pad ? kActions[action].pad : kActions[action].defaults);
    for (size_t i = 0; i < g_keys.size(); ++i)
        if (i != action) std::erase_if(keys, [i](int key) { return std::ranges::find(g_keys[i], key) != g_keys[i].end(); });
    return keys;
}

void SetKeys(size_t action, const Group& group, const std::vector<int>& keys) {
    std::erase_if(g_keys[action], [&](int key) { return IsPad(key) == group.pad; });
    g_keys[action].insert(g_keys[action].end(), keys.begin(), keys.end());
}

void Save(size_t action, const Group& group) {
    toml::array names;
    for (int key : g_keys[action])
        if (IsPad(key) == group.pad) names.emplace_back(KeyName(key));
    toml::value list(std::move(names));
    list.as_array_fmt().fmt = toml::array_format::oneline;
    RuntimeConfigFile::WriteSetting(group.section, kActions[action].name, toml::format(list));
    ++g_keysVersion;
}
void SaveFor(size_t action, int key) { Save(action, kGroups[IsPad(key) ? 1 : 0]); }

// Reads a section of Config.toml, and writes out the actions it does not have so they are easy to find and edit.
void LoadGroup(const toml::value& file, const Group& group) {
    const auto* section = file.is_table() && file.contains(group.section) ? &file.at(group.section) : nullptr;
    const auto has = [&](size_t i) { return section != nullptr && section->is_table() && section->contains(kActions[i].name); };
    for (size_t i = 0; i < kActions.size(); ++i) {
        if (!has(i)) continue;
        const auto& list = section->at(kActions[i].name);
        const auto add = [&](const toml::value& value) {
            const int key = value.is_string() ? FindKey(value.as_string()) : 0;
            if (key > 0 && IsPad(key) == group.pad) g_keys[i].push_back(key);
            else RT_LOG(RT_TAG_RUNTIME) << "Config.toml: a key for \"" << kActions[i].name << "\" is not known" << std::endl;
        };
        if (list.is_array()) for (const auto& value : list.as_array()) add(value);
        else add(list);
    }
    // A file from the first version: what the player left as it was follows the new defaults.
    if (!group.pad && !has(kActionFriends)) {
        for (size_t i = 0; i < kActions.size(); ++i) {
            if (!has(i) || kActions[i].before.empty() || g_keys[i] != FindKeys(kActions[i].before)) continue;
            if (auto keys = FreeDefaults(i, group); !keys.empty()) {
                g_keys[i] = std::move(keys);
                Save(i, group);
            }
        }
    }
    for (size_t i = 0; i < kActions.size(); ++i) {
        if (has(i)) continue;
        SetKeys(i, group, FreeDefaults(i, group));
        Save(i, group);
    }
}

void Load() {
    if (g_loaded) return;
    g_loaded = true;
    toml::value file;
    try {
        file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
    } catch (const std::exception&) {
        file = toml::table{};
    }
    for (const Group& group : kGroups) LoadGroup(file, group);
}

void Assign(size_t action, int key) {
    for (size_t i = 0; i < g_keys.size(); ++i) {
        const auto before = g_keys[i].size();
        std::erase(g_keys[i], key);
        if (i != action && g_keys[i].size() != before) SaveFor(i, key);
    }
    g_keys[action].push_back(key);
    SaveFor(action, key);
}

bool Has(size_t action, int key) { return std::ranges::find(g_keys[action], key) != g_keys[action].end(); }

void Use(Device device) {
    g_device = device;
    g_travel = 0.0f;
}

void Press(int input) {
    g_down[input] = true;
    Use(DeviceOf(input));
    for (size_t i = 0; i < kActions.size(); ++i) {
        if (!Has(i, input)) continue;
        g_phoneCode |= kActions[i].button == kPhoneCode;
        if (i == kActionA && IsMouse(input)) {
            g_click = Click::New;
            g_clickTaken = false;
            g_clickAge = 0;
        } else if (!IsPad(input)) {
            g_tapped |= kActions[i].button;
        }
    }
}

// True when the key wrote something. What it writes follows the player's keyboard layout.
bool Write(const SDL_KeyboardEvent& key) {
    constexpr size_t kMost = 256;    // bytes, of what is pasted
    if ((key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0 && (key.mod & SDL_KMOD_ALT) == 0) {
        if (SDL_GetKeyFromScancode(key.scancode, SDL_KMOD_NONE, false) != SDLK_V) return false;
        if (char* pasted = SDL_GetClipboardText()) {
            g_text.append(pasted, SDL_strnlen(pasted, kMost));
            SDL_free(pasted);
        }
        return true;
    }
    if ((key.mod & SDL_KMOD_LALT) != 0 && (key.mod & SDL_KMOD_CTRL) == 0) return false;    // the menu bar's
    if (key.scancode == SDL_SCANCODE_BACKSPACE) {
        g_text += '\b';
        return true;
    }
    if (key.scancode >= SDL_SCANCODE_KP_1 && key.scancode <= SDL_SCANCODE_KP_0) {
        g_text += static_cast<char>('0' + (key.scancode - SDL_SCANCODE_KP_1 + 1) % 10);
        return true;
    }
    const SDL_Keycode code = SDL_GetKeyFromScancode(key.scancode, key.mod, false);
    if (code < ' ' || code == SDLK_DELETE || code > 0x10FFFF || (code == ' ' && !g_textSpace)) return false;
    std::array<char, 4> bytes{};
    g_text.append(bytes.data(), static_cast<size_t>(SDL_UCS4ToUTF8(code, bytes.data()) - bytes.data()));
    return true;
}

void Release(int input) {
    g_down[input] = false;
    if (IsMouse(input) && Has(kActionA, input)) g_clickHeld = false;
}

// What a controller's button is by its label, so A is the one that says A on Nintendo's too, where it is on the right.
int PadButton(SDL_Gamepad* pad, int button) {
    switch (SDL_GetGamepadButtonLabel(pad, static_cast<SDL_GamepadButton>(button))) {
    case SDL_GAMEPAD_BUTTON_LABEL_A: return SDL_GAMEPAD_BUTTON_SOUTH;
    case SDL_GAMEPAD_BUTTON_LABEL_B: return SDL_GAMEPAD_BUTTON_EAST;
    case SDL_GAMEPAD_BUTTON_LABEL_X: return SDL_GAMEPAD_BUTTON_WEST;
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return SDL_GAMEPAD_BUTTON_NORTH;
    default: return button;
    }
}

// Whether the key list is on screen and waits for a new key. It may be in a window of its own, and a controller's
// events belong to no window.
bool Waiting() { return g_capture >= 0 && SDL_GetTicks() - g_settingsDrawn < 500; }

bool Has(int input) {
    for (size_t i = 0; i < kActions.size(); ++i)
        if (Has(i, input)) return true;
    return false;
}
bool TakenByNextPress(int input) {
    if (!g_atNextPress || !Has(input) || FsMenu::Active() || (IsMouse(input) && FsMenu::MouseOnBar())) return false;
    return std::exchange(g_atNextPress, nullptr)();
}

void SetPad(SDL_JoystickID id, int button, bool held, bool blocked) {
    PadState& pad = g_pads[id];
    if (pad.held[button] == held) return;
    pad.held[button] = held;
    const int input = kPad + button;
    if (held) {
        if (const SDL_GamepadType type = SDL_GetGamepadTypeForID(id); type != g_padType) {
            g_padType = type;
            ++g_keysVersion;    // its buttons may have other names
        }
        if (Waiting()) {
            Assign(static_cast<size_t>(g_capture), input);
            g_capture = -1;
        } else if (TakenByNextPress(input)) {
            return;
        } else if (!blocked) {
            pad.down[button] = true;
            for (size_t i = 0; i < kActions.size(); ++i) if (Has(i, input)) pad.tapped |= kActions[i].button;
            g_lastPad = id;
            Press(input);
        }
    } else if (pad.down[button]) {
        pad.down[button] = false;
        if (std::ranges::none_of(g_pads, [button](const auto& other) { return other.second.down[button]; })) Release(input);
    }
}

void HandlePad(const SDL_Event& event, bool blocked) {
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const int button = PadButton(SDL_GetGamepadFromID(event.gbutton.which), event.gbutton.button);
        if (button >= 0 && button < kPadButtons) SetPad(event.gbutton.which, button, event.gbutton.down, blocked);
        return;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const SDL_JoystickID id = event.gaxis.which;
        const float value = static_cast<float>(event.gaxis.value) / 32767.0f;
        PadState& pad = g_pads[id];
        // Let go later than pressed, so a stick that trembles at the edge does not press twice.
        const auto past = [](bool held, float amount) { return amount > (held ? 0.35f : 0.55f); };
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            const int button = kTriggers + (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? 1 : 0);
            SetPad(id, button, past(pad.held[button], value), blocked);
            return;
        }
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) pad.x = value;
        else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) pad.y = value;
        else return;
        // Slightly slanted is still straight: a direction counts from half as far as the other one.
        const float x = std::abs(pad.x) * 2 > std::abs(pad.y) ? pad.x : 0.0f, y = std::abs(pad.y) * 2 > std::abs(pad.x) ? pad.y : 0.0f;
        const float amounts[] = {-y, y, -x, x};
        for (int i = 0; i < 4; ++i) SetPad(id, kStick + i, past(pad.held[kStick + i], amounts[i]), blocked);
        return;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
        for (int i = 0; i < static_cast<int>(kPadNames.size()); ++i) SetPad(event.gdevice.which, i, false, blocked);
        g_pads.erase(event.gdevice.which);
        return;
    }
    default:
        return;
    }
}
} // namespace

void AtNextPress(std::function<bool()> then) { g_atNextPress = std::move(then); }

bool HandleEvent(const SDL_Event& event, bool blocked, bool elsewhere) {
    Load();
    if (event.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && event.type <= SDL_EVENT_GAMEPAD_REMOVED) {
        HandlePad(event, blocked);
        return false;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !blocked && !elsewhere && !Waiting() &&
        QuickChat::HandleEvent(event, g_textFrames > 0 || Has(static_cast<int>(event.key.scancode)))) {
        Use(Device::Keyboard);
        return true;
    }
    if (event.type >= SDL_EVENT_MOUSE_MOTION && event.type <= SDL_EVENT_MOUSE_WHEEL && QuickChat::HasMouse()) blocked = true;
    int input = 0;
    bool down = false;
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        input = event.key.scancode;
        down = event.type == SDL_EVENT_KEY_DOWN;
        if (down && !blocked && g_textFrames > 0 && Write(event.key)) {
            Use(Device::Keyboard);
            return true;
        }
        if (event.key.repeat) return false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button < 1 || event.button.button >= kMouseNames.size()) return false;
        input = kMouse + event.button.button;
        down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (blocked) return false;
        g_moved = true;
        g_travel += std::abs(event.motion.xrel) + std::abs(event.motion.yrel);
        if (g_travel >= kNudge) Use(Device::Mouse);
        return false;
    case SDL_EVENT_MOUSE_WHEEL:
        if (blocked) return false;
        g_wheel += event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
        Use(Device::Mouse);
        return false;
    default:
        return false;
    }
    if (input <= 0 || input >= kInputs) return false;
    if (!down) {
        Release(input);
        return false;
    }
    if (!elsewhere && TakenByNextPress(input)) return true;
    const bool inGame = g_captureEnds != 0 && Waiting();
    if (!blocked && !inGame) g_capture = -1; // the settings were closed while they waited for a key
    if (g_capture >= 0) {
        // F10 belongs to the menu bar, and clicks on the settings themselves must keep working.
        if (input != SDL_SCANCODE_F10 && !(input >= kMouse && !inGame && ImGui::GetIO().WantCaptureMouse)) {
            if (input != SDL_SCANCODE_DELETE) Assign(static_cast<size_t>(g_capture), input);
            g_capture = -1;
            return true;
        }
        return false;
    }
    // Shortcuts such as Alt+Enter (full screen) and Alt+Tab are not for the game.
    if (blocked || (input < kMouse && (event.key.mod & (SDL_KMOD_ALT | SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0)) return false;
    if (input >= SDL_SCANCODE_1 && input <= SDL_SCANCODE_0) g_digits.push_back({(input - SDL_SCANCODE_1 + 1) % 10, 0});
    if (input >= SDL_SCANCODE_KP_1 && input <= SDL_SCANCODE_KP_0) g_digits.push_back({(input - SDL_SCANCODE_KP_1 + 1) % 10, 0});
    Press(input);
    return false;
}

uint32_t TakeButtons() {
    Load();
    uint32_t buttons = g_tapped;
    g_tapped = 0;
    for (size_t i = 0; i < kActions.size(); ++i)
        for (int key : g_keys[i])
            if (!IsPad(key) && g_down[key] && !(i == kActionA && IsMouse(key))) buttons |= kActions[i].button;

    if (g_click == Click::New) {
        g_click = GetPointer().inside ? Click::Offered : Click::None;    // the bars beside the picture do nothing
    } else if (g_click == Click::Offered && (g_over != Over::Selecting || ++g_clickAge > kPatience)) {
        // A click on something that can't be selected after all does nothing.
        g_click = Click::None;
        if (g_over != Over::Nothing && g_over != Over::Selecting) {
            buttons |= kActions[kActionA].button;
            g_clickHeld = std::ranges::any_of(g_keys[kActionA], [](int key) { return IsMouse(key) && g_down[key]; });
        }
    } else if (g_clickHeld) {
        buttons |= kActions[kActionA].button;
    }
    g_still = g_moved ? 0 : std::min(g_still + 1, kPatience);
    if (g_still == kPatience) g_travel = 0.0f;
    g_active = g_moved || g_click == Click::Offered || (g_over == Over::Selecting && g_still < kPatience);
    g_moved = false;
    g_over = Over::Unknown;
    ++g_frame;
    if (g_textFrames > 0 && --g_textFrames == 0) ++g_keysVersion;
    g_frameWheel = static_cast<int>(std::trunc(g_wheel));
    g_wheel -= static_cast<float>(g_frameWheel);
    ++g_tapAge;
    if (g_pressGap) {
        g_pressGap = false;
    } else if (!g_presses.empty()) {
        buttons |= g_presses.front();
        g_presses.pop_front();
        g_pressGap = true;
    }
    // A number that no screen wanted is forgotten.
    for (Digit& digit : g_digits) ++digit.age;
    while (!g_digits.empty() && g_digits.front().age > 60) g_digits.pop_front();
    const auto real = [](uint32_t all) {
        all &= ~kPhoneCode;    // no button of the game's
        return (all & kFriends) == 0 ? all : (all & ~kFriends) | (g_friends ? kOne | kB : 0);
    };
    g_ownButtons = buttons = real(buttons);
    for (auto& [id, pad] : g_pads) {
        pad.buttons = std::exchange(pad.tapped, 0);
        for (size_t i = 0; i < kActions.size(); ++i)
            for (int key : g_keys[i]) if (IsPad(key) && pad.down[key - kPad]) pad.buttons |= kActions[i].button;
        buttons |= pad.buttons = real(pad.buttons);
    }
    return buttons;
}

bool TakePhoneCode() { return std::exchange(g_phoneCode, false); }
uint32_t OwnButtons() { return g_ownButtons; }
uint32_t PadButtons(uint32_t pad) {
    const auto found = g_pads.find(pad);
    return found == g_pads.end() ? 0 : found->second.buttons;
}
std::vector<uint32_t> Pads() {
    std::vector<uint32_t> all;
    for (const auto& [id, pad] : g_pads) all.push_back(id);
    return all;
}
uint32_t LastPad() { return g_lastPad; }

Pointer GetPointer() {
    Pointer pointer;
    pointer.inside = aurora::gamepad::get_mouse_pointer(&pointer.x, &pointer.y);
    pointer.active = g_active && pointer.inside;
    pointer.rested = g_still >= kRest || g_click == Click::Offered;
    return pointer;
}

void SetOver(Over over) { g_over = over; }

bool ClickStillDown() {
    return g_clickTaken && std::ranges::any_of(g_keys[kActionA], [](int key) { return IsMouse(key) && g_down[key]; });
}

bool TakeClick() {
    if (g_click != Click::Offered) return false;
    g_click = Click::None;
    g_clickTaken = true;
    return true;
}

void WheelPresses(uint32_t up, uint32_t down) {
    const int steps = std::exchange(g_frameWheel, 0);
    for (int i = 0; i < std::abs(steps) && g_presses.size() < 8; ++i) g_presses.push_back(steps > 0 ? up : down);
}

int TakeWheel() { return std::exchange(g_frameWheel, 0); }

void Tap(uint32_t button, int selected) {
    if (!g_presses.empty() || g_pressGap || (selected == g_tapFrom && g_tapAge < 15)) return;
    g_presses.push_back(button);
    g_tapFrom = selected;
    g_tapAge = 0;
}

int TakeDigit() {
    if (g_digits.empty()) return -1;
    const int value = g_digits.front().value;
    g_digits.pop_front();
    return value;
}

std::string TakeText(bool space) {
    if (g_textFrames == 0) {
        g_text.clear();
        ++g_keysVersion;    // letters stop being buttons; see HintFor
    }
    g_textFrames = 10;    // some screens don't run in every frame
    g_textSpace = space;
    return std::exchange(g_text, {});
}

void CopyText(const std::string& text) {
    if (!SDL_SetClipboardText(text.c_str())) RT_LOG(RT_TAG_RUNTIME) << "Clipboard: " << SDL_GetError() << std::endl;
}

uint32_t Frame() { return g_frame; }

Device LastDevice() { return g_device; }
void Used(Device device) { Use(device); }
uint32_t KeysVersion() { return g_keysVersion; }

void SetFriendsShown(bool shown) {
    if (shown == g_friends) return;
    g_friends = shown;
    ++g_keysVersion;
}

namespace {
// What is written on a button of the controller used last.
std::string PadHint(int button) {
    enum { Xbox, PlayStation, Nintendo } maker = Xbox;
    switch (g_padType) {
    case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5:
        maker = PlayStation;
        break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        maker = Nintendo;
        break;
    default:
        break;
    }
    struct Names { int button; const char* names[3]; };
    static constexpr Names kNames[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, {"A", "Cross", "A"}}, {SDL_GAMEPAD_BUTTON_EAST, {"B", "Circle", "B"}},
        {SDL_GAMEPAD_BUTTON_WEST, {"X", "Square", "X"}}, {SDL_GAMEPAD_BUTTON_NORTH, {"Y", "Triangle", "Y"}},
        {SDL_GAMEPAD_BUTTON_BACK, {"Back", "Back", "-"}}, {SDL_GAMEPAD_BUTTON_START, {"Start", "Start", "+"}},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, {"LS", "L3", "LS"}}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, {"RS", "R3", "RS"}},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, {"LB", "L1", "L"}}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, {"RB", "R1", "R"}},
        {kTriggers, {"LT", "L2", "ZL"}}, {kTriggers + 1, {"RT", "R2", "ZR"}},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, {"Up", "Up", "Up"}}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, {"Down", "Down", "Down"}},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, {"Left", "Left", "Left"}}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, {"Right", "Right", "Right"}},
        {kStick, {"Up", "Up", "Up"}}, {kStick + 1, {"Down", "Down", "Down"}},
        {kStick + 2, {"Left", "Left", "Left"}}, {kStick + 3, {"Right", "Right", "Right"}},
    };
    const auto found = std::ranges::find(kNames, button, &Names::button);
    return found != std::end(kNames) ? found->names[maker] : "";
}
} // namespace

Hint HintFor(uint32_t button) {
    Load();
    if (button == kOne && g_friends) button = kFriends;
    if (button == kFriends && g_textFrames > 0) return {1, {}, {}};    // its key writes a letter now, but a click works
    const auto action = std::ranges::find(kActions, button, &Action::button);
    if (action == kActions.end()) return {};
    const auto& keys = g_keys[static_cast<size_t>(action - kActions.begin())];
    // The first of the list for each device is the one to show. Keyboard and mouse are used together, so either will
    // do when the other has nothing; a controller is shown only to who uses one.
    const auto wanted = std::ranges::find_if(keys, [](int key) { return DeviceOf(key) == g_device; });
    const auto other = std::ranges::find_if(keys, [](int key) { return !IsPad(key); });
    if (wanted == keys.end() && other == keys.end()) return button == kFriends ? Hint{.mouse = 1} : Hint{};    // a click on the prompt always works
    const int input = wanted != keys.end() ? *wanted : *other;
    if (IsPad(input)) return {.pad = PadHint(input - kPad)};
    if (IsMouse(input)) return {.mouse = input - kMouse};
    const auto scancode = static_cast<SDL_Scancode>(input);
    return {.key = SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false)), .usKey = SDL_GetScancodeName(scancode)};
}

int ActionCount() { return static_cast<int>(kActions.size()); }
std::string ActionName(int action) { return kActions[static_cast<size_t>(action)].name; }
std::vector<std::string> KeysOf(int action) {
    Load();
    std::vector<std::string> names;
    for (int key : g_keys[static_cast<size_t>(action)]) names.push_back(KeyName(key));
    return names;
}
void RemoveKey(int action, int key) {
    auto& keys = g_keys[static_cast<size_t>(action)];
    if (key < 0 || key >= static_cast<int>(keys.size())) return;
    const int input = keys[static_cast<size_t>(key)];
    keys.erase(keys.begin() + key);
    SaveFor(static_cast<size_t>(action), input);
}
void UseDefaultKeys() {
    for (size_t i = 0; i < kActions.size(); ++i) {
        for (const Group& group : kGroups) {
            SetKeys(i, group, FindKeys(group.pad ? kActions[i].pad : kActions[i].defaults));
            Save(i, group);
        }
    }
}
void Capture(int action) {
    g_capture = action;
    g_settingsDrawn = SDL_GetTicks();
    g_captureEnds = g_settingsDrawn + 10000;
}
bool Capturing() {
    if (g_captureEnds == 0) return false;
    const uint64_t now = SDL_GetTicks();
    if (g_capture >= 0 && now < g_captureEnds) {
        g_settingsDrawn = now;
        return true;
    }
    g_capture = -1;
    g_captureEnds = 0;
    return false;
}

void DrawSettings() {
    Load();
    g_settingsDrawn = SDL_GetTicks();
    ImGui::TextUnformatted("Click a key to remove it, or + to add one.");
    if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_SizingFixedFit)) {
        for (size_t i = 0; i < kActions.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(kActions[i].label);
            ImGui::TableNextColumn();
            int remove = -1;
            for (size_t k = 0; k < g_keys[i].size(); ++k) {
                ImGui::PushID(static_cast<int>(k));
                if (ImGui::Button(KeyName(g_keys[i][k]).c_str())) remove = static_cast<int>(k);
                ImGui::PopID();
                ImGui::SameLine();
            }
            if (ImGui::Button(g_capture == static_cast<int>(i) ? "Press a key or button, or Delete to cancel" : "+")) {
                g_captureEnds = 0;
                g_capture = g_capture == static_cast<int>(i) ? -1 : static_cast<int>(i);
            }
            if (remove >= 0) RemoveKey(static_cast<int>(i), remove);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("Use the default keys")) UseDefaultKeys();
    ImGui::TextUnformatted("\"Pad\" is a game controller, with the names on an Xbox one. Every connected controller works.");
    ImGui::TextUnformatted("Number keys type an amount. The mouse wheel moves through menus and changes amounts.");
}

} // namespace FsInput
