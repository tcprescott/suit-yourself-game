// A save takes a moment and never stops the game, so the card stays a little longer than that, or nobody would see it.
// It is only drawn: it takes no input, and the game doesn't know of it.
#include "fs_saving_sign.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <numbers>

#include <aurora/imgui.h>
#include <imgui.h>

#include "fs_card_picture.h"
#include "runtime_config.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace FsSavingSign {
namespace {
constexpr double kShown = 1.4, kFade = 0.2, kTurn = 1.4;    // seconds: at least, in and out, and for one turn

// The game writes these, and the picture may be drawn on another thread.
std::atomic<double> g_began{-1}, g_until{-1};

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The card, in the middle of a square, from the player's own disc. Empty without it.
const FsIconArt::Picture& Card() {
    static const FsIconArt::Picture card = [] {
        std::ifstream file(RuntimeConfigFile::ResolvedDvdRoot() / "files" / "game" / "game_board.cmpres", std::ios::binary);
        const FsIconArt::Picture found = FsCardPicture::SuitYourself({std::istreambuf_iterator<char>(file), {}});
        const int side = std::max(found.width, found.height);
        FsIconArt::Picture square(side, side);
        if (side != 0) FsIconArt::Place(square, found, (side - found.width) / 2, (side - found.height) / 2);
        return square;
    }();
    return card;
}

// Textures have no smaller copies of themselves, so there is one for each range of sizes, made when it is needed.
ImTextureID Texture(float pixels) {
    static constexpr std::array kSizes{48, 96, 192};
    static std::array<ImTextureID, kSizes.size()> textures{};
    size_t i = 0;
    while (i + 1 < kSizes.size() && static_cast<float>(kSizes[i]) < pixels) ++i;
    if (textures[i] == ImTextureID{} && Card().width != 0) {
        const FsIconArt::Picture small = FsCardPicture::Shrink(Card(), kSizes[i]);
        textures[i] = aurora_imgui_add_texture(static_cast<uint32_t>(small.width), static_cast<uint32_t>(small.height), small.rgba.data());
    }
    return textures[i];
}
} // namespace

void Began() {
    const double now = Now();
    if (now >= g_until) g_began = now;    // or the card is still there from the save before, and turns on
    g_until = now + kShown;
}

void GoesOn() { g_until = std::max(g_until.load(), Now() + kFade); }

void Draw() {
    const double now = Now(), began = g_began, until = g_until;
    float left = 0, top = 0, width = 0, height = 0;    // the game's picture as parts of the window, without black bars
    if (now >= until || !aurora::window::get_picture_area(left, top, width, height)) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float unit = height * viewport->Size.y / 480.0f, side = 40 * unit;
    const ImTextureID texture = Texture(side * ImGui::GetIO().DisplayFramebufferScale.y);
    if (texture == ImTextureID{}) return;

    // Below the players' cash in a match, and beside the button help in the menus.
    const ImVec2 middle(viewport->Pos.x + (left + width) * viewport->Size.x - 34 * unit,
                        viewport->Pos.y + (top + height) * viewport->Size.y - 29 * unit);
    const float half = side / 2, across = half * static_cast<float>(std::cos((now - began) / kTurn * 2 * std::numbers::pi));
    const float alpha = static_cast<float>(std::clamp(std::min(now - began, until - now) / kFade, 0.0, 1.0));
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const auto draw = [&](float shift, ImU32 color) {
        // Both sides look the same, so the back isn't mirrored.
        const float x = std::max(std::abs(across), unit);
        list.AddImage(texture, ImVec2(middle.x - x + shift, middle.y - half + shift), ImVec2(middle.x + x + shift, middle.y + half + shift),
                      ImVec2(0, 0), ImVec2(1, 1), color);
    };
    draw(1.5f * unit, IM_COL32(0, 0, 0, static_cast<int>(110 * alpha)));
    draw(0, IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)));
}

} // namespace FsSavingSign
