// Where the menu bar of the game's window is: above the picture in a window, and over it in full screen when the mouse
// is at the top.
#include "fs_menu.h"

#include "fs_game_hold.h"

#include <SDL3/SDL_video.h>
#include <aurora/aurora.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace aurora::window {
void set_picture_top(uint32_t pixels); // lib/window.cpp; from 50-aurora-menu-room.patch
}

namespace FsMenu {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace place_detail {

int g_growth = 0;
bool g_grown = false;

// Makes the window taller by the bar, once, so that the picture keeps the size it had without it.
void Grow(int bar) {
    SDL_Window* const window = aurora_get_window();
    if (g_grown || window == nullptr || (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED)) != 0) return;
    g_grown = true;
    int width = 0, height = 0, x = 0, y = 0, above = 0, below = 0;
    SDL_Rect screen{};
    if (!SDL_GetWindowSize(window, &width, &height) || !SDL_GetWindowPosition(window, &x, &y) ||
        !SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &screen)) return;
    SDL_GetWindowBordersSize(window, &above, nullptr, &below, nullptr);
    g_growth = std::clamp(screen.h - height - above - below, 0, bar);
    if (g_growth == 0) return;
    const int lowest = screen.y + screen.h - below - height - g_growth;
    if (y > lowest) SDL_SetWindowPosition(window, x, lowest);
    SDL_SetWindowSize(window, width, height + g_growth);
}

} // namespace place_detail

unsigned WindowGrowth() { return static_cast<unsigned>(place_detail::g_growth); }

void PlaceBar(float scale) {
    // Tests that compare the picture with the original game's have no bar.
    static const bool compared = std::getenv("FS_TEST_REMOTE") != nullptr;
    const bool window = aurora_get_display_mode() == AURORA_DISPLAY_MODE_WINDOWED;
    BarMode mode = window ? BarMode::Always : BarMode::AtEdge;
    if (compared || HasSystemBar()) mode = BarMode::OnDemand;
    const float height = mode == BarMode::Always ? BarHeight(scale) : 0.0f;
    if (height > 0.0f) place_detail::Grow(static_cast<int>(height));
    aurora::window::set_picture_top(static_cast<uint32_t>(std::ceil(height * ImGui::GetIO().DisplayFramebufferScale.y)));
    // The Mii maker fills the window. The room stays, so that the picture is where it was afterwards.
    SetBarMode(GameHold::Covered() ? BarMode::OnDemand : mode, scale);
}

} // namespace FsMenu
