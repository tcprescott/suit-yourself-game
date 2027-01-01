// Plays the menus and the match faster than the original, and draws 60 frames per second instead of 30.
//
// The game draws a picture every second refresh of the screen, which is 30 a second, and moves everything by the
// time that passed: Render::End counts the refreshes since the last picture and gives them to GameSpeed::Manager,
// and animations, fades and waits all ask that. So going faster takes two changes. Each picture waits for one
// refresh instead of two, and each refresh counts as `speed` of them. At twice the speed that is 60 pictures a
// second, every one of them moving the game exactly as far as before. On a computer that can't draw 60 the steps
// get longer instead, as they did on a console that fell behind.
//
// Drawing 60 at the original speed takes only the first change: each picture then moves the game half as far. The
// few things that count pictures instead of time would run twice as fast, so they only count every second one; see
// "things that count pictures" below. The arcade games are full of them and keep the original 30.
//
// Sound and music are played against the real clock, so they keep their speed and pitch.
//
// In a match with others every copy uses the host's speed, or each would wait for the slowest. A copy that has fallen
// behind the others plays at the fastest speed until it has caught up.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string>

#include <imgui.h>
#include <toml.hpp>

#include "abi_bridge.h"
#include "fs_online_match.h"
#include "fs_speed.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_config.h"

namespace FsSpeed {
namespace {
constexpr const char* kSection = "speed";
constexpr int kFastest = 3;
constexpr uint32_t kLongestStep = 6;    // refreshes in one step. The game itself allows 10.

struct Setting {
    const char* name;     // in Config.toml
    const char* label;    // in the "Game speed" window
    int value;            // the default
    int least, most;
};
Setting g_menus{"menus", "Menus", 2, 1, kFastest};
Setting g_match{"match", "Match", 2, 1, kFastest};
Setting g_pictures{"fps", "Frames per second", 60, 30, 60};
constexpr std::array<Setting*, 3> kSettings{&g_menus, &g_match, &g_pictures};
bool g_loaded = false;

int g_shared = 0;                    // the speed set for this match, by the host or a preset; 0 if there is none
bool g_catchingUp = false;           // this copy shows what the others have already played

int g_speed = 1;                     // for the picture being made
uint32_t g_counted = 0;              // refreshes since the last whole step of the original, which took two
bool g_wholeStep = true;             // this picture completes one
uint32_t g_lastButton = 0;           // when a button was last held, or the screen changed
int32_t g_lastScene = -1;

void Load() {
    if (g_loaded) return;
    g_loaded = true;
    toml::value file;
    try {
        file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
    } catch (const std::exception&) {
        file = toml::table{};
    }
    const auto* section = file.is_table() && file.contains(kSection) ? &file.at(kSection) : nullptr;
    for (Setting* setting : kSettings) {
        if (section != nullptr && section->is_table() && section->contains(setting->name) &&
            section->at(setting->name).is_integer()) {
            setting->value = static_cast<int>(std::clamp<int64_t>(section->at(setting->name).as_integer(), setting->least, setting->most));
        } else {
            RuntimeConfigFile::WriteSetting(kSection, setting->name, std::to_string(setting->value));
        }
    }
}

// ---- what is on screen ----

constexpr uint32_t kSceneManager = 0x80817DC4;    // Game::GameSequenceManager, while the menus run
constexpr uint32_t kProgress = 0x80817708;        // Game::GameProgress, during a match
constexpr uint32_t kSequence = 0x8054BA44;        // Sequence::Manager: a list whose first entry is on screen
// The vtables of a match, which has no progress while it loads and on its podium, and of the results.
constexpr uint32_t kMatchObject = 0x8044F1A0, kResultObject = 0x8044F1E0;
constexpr uint32_t kModes = 0x80413470;           // what each mode of a match is, 0x24 bytes each
constexpr int32_t kNoScene = -1, kOpening = 2;
constexpr uint32_t kAuction = 0x19;               // a step of a turn that is played against a clock
constexpr uint32_t kGameManager = 0x8081774C;     // Game::GameManager, whose +0x458 is the arcade game being played
constexpr int32_t kArcade = 0x7C;                 // the mode of a match that prepares and plays it

// How long the menus keep hurrying after the last button or change of screen. When the player only looks,
// the scenery behind the menus moves as it always did.
constexpr uint32_t kHurry = 90;

// The clock here: refreshes of the screen since the start, 60 a second.
uint32_t Now() { return Memory::Read32(0x8081899Cu); }

uint32_t Object(uint32_t pointer) {
    const uint32_t object = Memory::Read32(pointer);
    return object >= 0x80000000u ? object : 0;
}

bool Online(CpuContext* ctx) {
    static const auto isInWifi = ::GuestFunctions::NextTranslation(0x8020E928u);
    const uint32_t r3 = ctx->gpr[3], lr = ctx->lr;
    (*isInWifi)(ctx);
    const bool online = ctx->gpr[3] != 0;
    ctx->gpr[3] = r3;
    ctx->lr = lr;
    return online;
}

int MenuSpeed(int32_t scene) {
    const uint32_t now = Now();
    if (scene != g_lastScene) g_lastButton = now;
    g_lastScene = scene;
    return scene != kOpening && now - g_lastButton < kHurry ? g_menus.value : 1;
}

int MatchSpeed() {
    if (g_shared == 0) return g_match.value;
    return g_catchingUp ? kFastest : g_shared;
}

struct Pace {
    int speed;
    bool smooth;    // one refresh for each picture, not two
};

Pace PaceNow(CpuContext* ctx) {
    Load();
    bool smooth = g_pictures.value > 30;
    if (g_menus.value == 1 && g_match.value == 1 && g_shared == 0 && !smooth) return {1, false};
    const uint32_t match = Object(kGameManager);
    if (match != 0 && Object(match + 0x458u) != 0) return {1, false};
    int speed = 1;
    if (const uint32_t progress = Object(kProgress)) {
        const int32_t mode = static_cast<int32_t>(Memory::Read32(progress + 0x38));
        const uint32_t step = mode < 0 ? 0 : Memory::Read32(kModes + static_cast<uint32_t>(mode) * 0x24u + 0x18u);
        speed = step == kAuction || mode == kArcade ? 1 : MatchSpeed();
    } else if (const uint32_t manager = Object(kSceneManager)) {
        const int32_t scene = static_cast<int32_t>(Memory::Read32(manager + 0x2A8u));
        if (scene != kNoScene) speed = MenuSpeed(scene);
    } else if (const uint32_t list = Object(kSequence)) {
        const uint32_t sequence = Object(list);
        const uint32_t type = sequence != 0 ? Memory::Read32(sequence) : 0;
        if (type == kMatchObject || type == kResultObject) speed = MatchSpeed();
    }
    // In the original's own online mode, other people's games have to keep pace with this one.
    if (g_shared == 0 && (speed > 1 || smooth) && Online(ctx)) return {1, false};
    return {speed, smooth || speed > 1};
}
} // namespace

void NoteButtons(uint32_t held) {
    if (held != 0) g_lastButton = Now();
}

int Get(What what) {
    Load();
    return kSettings[static_cast<size_t>(what)]->value;
}

void Next(What what, int step) {
    Load();
    Setting& setting = *kSettings[static_cast<size_t>(what)];
    const int size = what == What::Pictures ? 30 : 1, wanted = setting.value + (step < 0 ? -size : size);
    setting.value = step == 0 && wanted > setting.most ? setting.least : std::clamp(wanted, setting.least, setting.most);
    RuntimeConfigFile::WriteSetting(kSection, setting.name, std::to_string(setting.value));
}

int HostSpeed() {
    Load();
    return g_shared != 0 ? g_shared : g_match.value;
}

void SetShared(int speed) {
    g_shared = std::clamp(speed, 1, kFastest);
}

void ClearShared() {
    g_shared = 0;
    g_catchingUp = false;
}

void SetWaiting(std::size_t decisions) {
    // One is normal: it has just arrived. From two on this copy is behind, until it has played them all.
    if (decisions >= 2) g_catchingUp = true;
    if (decisions == 0) g_catchingUp = false;
}

void DrawSettings() {
    Load();
    const auto choice = [](Setting& setting, int value, const std::string& label) {
        if (ImGui::RadioButton(label.c_str(), setting.value == value)) {
            setting.value = value;
            RuntimeConfigFile::WriteSetting(kSection, setting.name, std::to_string(value));
        }
    };
    for (Setting* setting : {&g_menus, &g_match}) {
        ImGui::PushID(setting->name);
        ImGui::TextUnformatted(setting->label);
        for (int speed = 1; speed <= kFastest; ++speed) {
            if (speed > 1) ImGui::SameLine();
            choice(*setting, speed, speed == 1 ? "Original" : std::to_string(speed) + "x");
        }
        ImGui::PopID();
    }
    ImGui::TextUnformatted("Auctions, arcade games and music keep their speed.");
    if (g_shared == 0) {
        ImGui::TextUnformatted("In an online match, everyone plays at the host's match speed.");
    } else {
        ImGui::Text("This match has a speed of its own: %s.", g_shared == 1 ? "original" : g_shared == 2 ? "2x" : "3x");
    }
    ImGui::Spacing();
    ImGui::TextUnformatted(g_pictures.label);
    choice(g_pictures, 30, "30 (original)");
    ImGui::SameLine();
    choice(g_pictures, 60, "60");
    ImGui::TextUnformatted("Arcade games stay at 30. Anything sped up is drawn at 60.");
}

// System::Render::End: waits for the screen, then tells the game how much time passed.
extern "C" void FS_RenderEnd(CpuContext* ctx) {
    OnlineMatch::EveryFrame();
    const Pace now = PaceNow(ctx);
    g_speed = now.speed;
    const uint32_t pace = Memory::Read32(ctx->gpr[3] + 0xC4u);
    Memory::Write8(pace + 0x10u, now.smooth ? 0 : 1);    // refreshes to wait for, besides the one it always does
    static const auto next = ::GuestFunctions::NextTranslation(0x80019694u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0019694, FS_RenderEnd, "FS_RenderEnd");

// GameSpeed::Manager::Set(refreshes).
extern "C" void FS_GameSpeedSet(CpuContext* ctx) {
    const uint32_t passed = ctx->gpr[4];
    if (g_speed > 1) ctx->gpr[4] = std::max(passed, std::min(passed * static_cast<uint32_t>(g_speed), kLongestStep));
    g_counted += ctx->gpr[4];
    g_wholeStep = g_counted >= 2;
    if (g_wholeStep) g_counted = 0;
    static const auto next = ::GuestFunctions::NextTranslation(0x80008A34u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0008A34, FS_GameSpeedSet, "FS_GameSpeedSet");

// ---- things that count pictures ----

// Key::KeyRepeat::Update counts pictures while a direction is held: 16 until it repeats, then a repeat every
// second one. Half steps don't count towards the 16. At twice the speed and more the first wait is a comfortable
// quarter of a second, but the selection would run away after it, so the repeats keep the original's 15 a second.
extern "C" void FS_KeyRepeatUpdate(CpuContext* ctx) {
    struct Repeat { uint32_t key = 0, last = 0; };
    static std::array<Repeat, 8> repeats;
    const uint32_t key = ctx->gpr[3];
    const uint32_t direction = Memory::Read32(key), before = Memory::Read32(key + 4u);
    static const auto next = ::GuestFunctions::NextTranslation(0x80066038u);
    (*next)(ctx);
    const uint32_t count = Memory::Read32(key + 4u);
    if (!g_wholeStep && count == before + 1u && Memory::Read32(key) == direction) {
        Memory::Write32(key + 4u, before);
        return;
    }
    if (count != 16u) return;
    auto slot = std::ranges::find(repeats, key, &Repeat::key);
    if (slot == repeats.end()) slot = std::ranges::find(repeats, 0u, &Repeat::key);
    if (slot == repeats.end()) return;
    const uint32_t now = Now();
    if (slot->key == key && now - slot->last < 4u) {
        Memory::Write32(key + 4u, 15u);    // not yet: look again at the next picture
        return;
    }
    *slot = {key, now};
}
REGISTER_NATIVE_WRAPPER_AS(0xF0066038, FS_KeyRepeatUpdate, "FS_KeyRepeatUpdate");

// Key::Control::check_repeat: a button counts as pressed again after it was held for 10 pictures. One countdown
// for each of the 16 buttons.
extern "C" void FS_ControlCheckRepeat(CpuContext* ctx) {
    const uint32_t countdowns = ctx->gpr[3] + 0x12u;
    std::array<uint8_t, 16> before;
    for (uint32_t i = 0; i < before.size(); ++i) before[i] = Memory::Read8(countdowns + i);
    static const auto next = ::GuestFunctions::NextTranslation(0x8000C7CCu);
    (*next)(ctx);
    if (g_wholeStep) return;
    for (uint32_t i = 0; i < before.size(); ++i) {
        // A button let go sets it to 0, which must stay: only a countdown that went down by one is put back.
        if (before[i] > 1 && Memory::Read8(countdowns + i) == before[i] - 1) Memory::Write8(countdowns + i, before[i]);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF000C7CC, FS_ControlCheckRepeat, "FS_ControlCheckRepeat");

// Game::SeManager::exec: the same sound is not started again within 3 pictures.
extern "C" void FS_SeManagerExec(CpuContext* ctx) {
    if (!g_wholeStep) return;
    static const auto next = ::GuestFunctions::NextTranslation(0x8003CDF0u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF003CDF0, FS_SeManagerExec, "FS_SeManagerExec");

// Game::AreaSlotUI::updateRot: turns the wheel that picks a district a little further. Answers whether it stopped.
extern "C" void FS_AreaSlotUpdateRot(CpuContext* ctx) {
    if (!g_wholeStep) {
        ctx->gpr[3] = 0;
        return;
    }
    static const auto next = ::GuestFunctions::NextTranslation(0x8017F63Cu);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF017F63C, FS_AreaSlotUpdateRot, "FS_AreaSlotUpdateRot");

// ---- things that count time twice ----

// Scene::Layout::Obj moves the animations of windows, buttons and menus. It scales the distance it is given by the
// length of the picture, but nearly everything that calls it has done so already. That never showed at 30 pictures,
// where the scale is 1. At 60 it is a half, and they would run at half speed. The few that ask for a plain 1 leave
// the scaling to it.
void ScaleOnce(CpuContext* ctx) {
    const float scale = std::bit_cast<float>(Memory::Read32(0x80814CB8u));
    if (ctx->fpr[1].d != 1.0 && scale > 0.0f) ctx->fpr[1].d /= scale;
}

extern "C" void FS_LayoutForward(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x80070D24u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0070D24, FS_LayoutForward, "FS_LayoutForward");

extern "C" void FS_LayoutBackward(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x80070E94u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0070E94, FS_LayoutBackward, "FS_LayoutBackward");

// Some looping animations last a single picture: they only hold a look, such as the colors of a menu line that is not
// selected. The game puts them back to 0 after each whole step. A half step stopped halfway to an end that was never
// meant to be seen, every other picture, and the menu flickered at 60 pictures and the original speed. So they stay at 0.
template <class Next>
void LoopWhole(CpuContext* ctx, Next next) {
    const uint32_t layout = ctx->gpr[3];
    const uint32_t animations = Memory::Read32(layout + 0x1Cu), count = Memory::Read32(layout + 0x20u);
    const auto place = [animations](uint32_t i) { return Memory::Read32(animations + i * 0x24u + 0xCu) + 0x10u; };
    std::array<uint32_t, 16> before;
    const uint32_t known = std::min<uint32_t>(count, before.size());
    for (uint32_t i = 0; i < known; ++i) before[i] = Memory::Read32(place(i));
    (*next)(ctx);
    for (uint32_t i = 0; i < known; ++i) {
        const uint32_t at = place(i);
        if (Memory::Read32(at) == before[i]) continue;    // not looped by this call
        if (Memory::Read16(Memory::Read32(at - 4u) + 8u) <= 1) Memory::Write32(at, 0);    // its length in pictures
    }
}

extern "C" void FS_LayoutLoop(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x80070F1Cu);
    LoopWhole(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0070F1C, FS_LayoutLoop, "FS_LayoutLoop");

extern "C" void FS_LayoutForwardNamed(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x800712DCu);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00712DC, FS_LayoutForwardNamed, "FS_LayoutForwardNamed");

extern "C" void FS_LayoutBackwardNamed(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x800715C8u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00715C8, FS_LayoutBackwardNamed, "FS_LayoutBackwardNamed");

extern "C" void FS_LayoutLoopNamed(CpuContext* ctx) {
    ScaleOnce(ctx);
    static const auto next = ::GuestFunctions::NextTranslation(0x8007184Cu);
    LoopWhole(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007184C, FS_LayoutLoopNamed, "FS_LayoutLoopNamed");

} // namespace FsSpeed
