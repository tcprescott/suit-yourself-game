// Opens and draws the Mii maker, libs/miimaker, over the game.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <imgui.h>

#include "aurora_events.h"
#include "fs_mii_face.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "miimaker/maker.h"

namespace FsMiiMaker {
namespace {
using Clock = std::chrono::steady_clock;

std::unique_ptr<miimaker::Maker> g_maker;
bool g_wanted = false;              // open it as soon as the fonts are in
std::optional<mii::Mii> g_mii;      // the Mii to change
bool g_exitAfterwards = false;      // the player closed the window, and is being asked about unsaved changes
float g_fontScale = 0.0f, g_newScale = 0.0f;    // what the fonts were made for, and what the window needs now
Clock::time_point g_newScaleSince, g_lastDraw;
ImGuiConfigFlags g_flags = 0;       // as they were before it opened

void MakeFonts(float scale) {
    // The fonts of the last time.
    if (ImGui::GetIO().Fonts->Fonts.Size > 1) ImGui::GetIO().Fonts->Clear();
    g_maker->loadFonts(scale);
    g_fontScale = g_newScale = scale;
}

template <std::size_t Count>
std::vector<ImU32> List(const std::array<ImU32, Count>& colors) { return {colors.begin(), colors.end()}; }

miimaker::Host MakeHost() {
    const FsMiiFace::Colors colors = FsMiiFace::ReadColors();
    miimaker::Host host;
    host.face = FsMiiFace::Get;
    host.save = FsMiis::SaveMii;
    host.skin = List(colors.skin);
    host.hair = List(colors.hair);
    host.eyes = List(colors.eyes);
    host.mouth = List(colors.mouth);
    host.glasses = List(colors.glasses);
    host.favorite = List(colors.favorite);
    return host;
}
} // namespace

void Open(std::optional<mii::Mii> mii) {
    if (IsOpen()) return;
    g_mii = std::move(mii);
    g_wanted = true;
}

bool IsOpen() { return g_maker != nullptr || g_wanted; }

void BetweenFrames() {
    // Events can also be handled while a frame is being drawn; fonts can't be changed then.
    if (!IsOpen() || ImGui::GetCurrentContext() == nullptr || ImGui::GetIO().Fonts->Locked) return;
    const ImGuiIO& io = ImGui::GetIO();
    const float scale = std::min(io.DisplaySize.x / 1920.0f, io.DisplaySize.y / 1080.0f) *
                        std::max(io.DisplayFramebufferScale.x, 0.01f);
    if (!(scale > 0.0f)) return;    // minimized
    if (!g_maker) {
        g_maker = std::make_unique<miimaker::Maker>(MakeHost(), std::exchange(g_mii, std::nullopt));
        g_wanted = false;
        MakeFonts(scale);
        // Only here can the keyboard and a controller move between the buttons; in the game they play.
        ImGuiIO& changed = ImGui::GetIO();
        g_flags = changed.ConfigFlags;
        changed.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    } else if (std::fabs(scale - g_newScale) > 0.001f) {
        // While the window is being resized the old fonts are stretched; new ones wait until it rests.
        g_newScale = scale;
        g_newScaleSince = Clock::now();
    } else if (g_newScale != g_fontScale && Clock::now() - g_newScaleSince > std::chrono::milliseconds(300)) {
        MakeFonts(scale);
    }
}

void Draw() {
    if (!g_maker) return;
    g_lastDraw = Clock::now();
    const bool open = g_maker->draw();
    if (!g_maker->leaving()) g_exitAfterwards = false;  // they chose to stay
    if (open) return;
    g_maker.reset();
    ImGui::GetIO().ConfigFlags = g_flags;
    if (g_exitAfterwards) ExitForAuroraWindowClose();
}

bool HoldExit() {
    // If nothing is being drawn, the player can't see the question, so let them out.
    if (!g_maker || Clock::now() - g_lastDraw > std::chrono::seconds(2) || !g_maker->unsaved()) return false;
    if (!g_maker->leaving()) g_maker->leave();
    g_exitAfterwards = true;
    return true;
}
} // namespace FsMiiMaker
