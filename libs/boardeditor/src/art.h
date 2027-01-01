// Everything the editor draws is made from shapes here. None of it comes from
// the game or from Fortune Avenue's square pictures.
#pragma once

#include <imgui.h>

#include "boardfile/board.h"

namespace boardeditor::art {

struct Fonts {
    ImFont* small = nullptr;
    ImFont* normal = nullptr;
    ImFont* large = nullptr;
};

constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kInk = IM_COL32(16, 26, 44, 255);

ImU32 districtColor(int district);
ImU32 mix(ImU32 a, ImU32 b, float t);
ImU32 fade(ImU32 color, float alpha);

// Text with an outline, like the game's own menus. `size` is in pixels.
void text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, const char* text,
          ImU32 color = kWhite, float outline = 0, ImU32 outlineColor = kInk);
void centered(ImDrawList* dl, ImFont* font, float size, ImVec2 middle, const char* text,
              ImU32 color = kWhite, float outline = 0, ImU32 outlineColor = kInk);

// A rounded box that goes from one color at the top to another at the bottom.
void gradientBox(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImU32 top, ImU32 bottom);

// One of the game's glossy menu buttons, without its label.
enum class Look { Blue, Gold, Orange, Off };
void glossy(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Look look);

// A board square, `size` pixels wide, with its top left corner at `pos`.
void square(ImDrawList* dl, const Fonts& fonts, ImVec2 pos, float size,
            const boardfile::Square& square);

} // namespace boardeditor::art
