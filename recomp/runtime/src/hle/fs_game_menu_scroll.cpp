// The scroll bar beside a list of ours that is longer than what fits, and the mouse on it. The lists themselves move in
// fs_game_menu.cpp and fs_game_menu_match.cpp. The bar is drawn over the game's picture, which knows nothing of it.
#include "fs_game_menu_parts.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include <imgui.h>

#include "fs_input.h"
#include "fs_picture_text.h"

namespace FsGameMenu {
namespace {
constexpr float kWidth = 9.0f, kLeast = 22.0f;    // of the bar, and the least height of its thumb: 480ths of the picture's height

// The game writes this, and the picture may be drawn on another thread.
std::mutex g_mutex;
struct Bar {
    parts::ScrollPlace place;
    size_t first = 0, fit = 1, all = 1;
    int frames = 0;    // it goes away by itself when its list doesn't run any more
} g_bar;
bool g_dragged = false;
float g_grip = 0;    // where on the thumb the mouse holds it

struct Thumb { float top, height; };
Thumb ThumbOf(const Bar& bar) {
    const float room = bar.place.bottom - bar.place.top;
    const float height = std::min(room, std::max(kLeast, room * static_cast<float>(bar.fit) / static_cast<float>(bar.all)));
    return {bar.place.top + (room - height) * static_cast<float>(bar.first) / static_cast<float>(std::max<size_t>(1, bar.all - bar.fit)), height};
}
} // namespace

size_t parts::Scrolled(size_t first, int by, size_t fit, size_t all) {
    const auto last = static_cast<std::ptrdiff_t>(all > fit ? all - fit : 0);
    return static_cast<size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(first) + by, 0, last));
}

void parts::ShowBar(const ScrollPlace& place, size_t first, size_t fit, size_t all) {
    const std::lock_guard lock(g_mutex);
    g_bar = {place, first, fit, all, all > fit ? 4 : 0};
}

void parts::HideBar() {
    const std::lock_guard lock(g_mutex);
    g_bar.frames = 0;
    g_dragged = false;
}

std::optional<size_t> parts::DragBar() {
    const std::lock_guard lock(g_mutex);
    const auto picture = FsPictureText::Picture();
    if (g_bar.frames == 0 || !picture) return std::nullopt;
    const FsInput::Pointer pointer = FsInput::GetPointer();
    const float x = pointer.x * picture->halfWidth, y = (pointer.y + 1) * 240;
    const Thumb thumb = ThumbOf(g_bar);
    if (g_dragged && !FsInput::ClickStillDown()) g_dragged = false;
    if (!g_dragged) {
        const bool over = pointer.inside && std::abs(x - g_bar.place.x) < kWidth && y >= g_bar.place.top && y <= g_bar.place.bottom;
        if (!over || !FsInput::TakeClick()) return std::nullopt;
        g_dragged = true;
        g_grip = y >= thumb.top && y <= thumb.top + thumb.height ? y - thumb.top : thumb.height / 2;
    }
    const float room = g_bar.place.bottom - g_bar.place.top - thumb.height;
    const float along = room > 0 ? std::clamp((y - g_grip - g_bar.place.top) / room, 0.0f, 1.0f) : 0.0f;
    return static_cast<size_t>(std::lround(along * static_cast<float>(g_bar.all - g_bar.fit)));
}

void NextFrame() {
    const std::lock_guard lock(g_mutex);
    if (g_bar.frames > 0) --g_bar.frames;
    else g_dragged = false;
}

void DrawBar() {
    Bar bar;
    {
        const std::lock_guard lock(g_mutex);
        bar = g_bar;
    }
    const auto picture = FsPictureText::Picture();
    if (bar.frames == 0 || !picture) return;
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const float u = picture->unit, x = bar.place.x, half = kWidth / 2;
    const Thumb thumb = ThumbOf(bar);
    list.AddRectFilled(picture->at(x - half, bar.place.top), picture->at(x + half, bar.place.bottom), IM_COL32(20, 34, 70, 200), half * u);
    list.AddRectFilled(picture->at(x - half + 1.5f, thumb.top + 1.5f), picture->at(x + half - 1.5f, thumb.top + thumb.height - 1.5f), IM_COL32(255, 178, 46, 255), (half - 1.5f) * u);
    list.AddRect(picture->at(x - half, bar.place.top), picture->at(x + half, bar.place.bottom), IM_COL32(255, 255, 255, 235), half * u, 0, 1.4f * u);
}
} // namespace FsGameMenu
