// The look of the panels in the game's own options, for panels that we draw over its picture with ImGui: the board
// browser uses it. Sizes are those of fs_picture_text.h: 480ths of the picture's height, x from the middle.
#pragma once

#include <imgui.h>
#include <string>

#include "fs_picture_text.h"

namespace FsPanelArt {
using FsPictureText::Area;
using FsPictureText::Side;

struct Box {
    float left, top, right, bottom;
    bool has(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
    float width() const { return right - left; }
    float height() const { return bottom - top; }
};

constexpr ImU32 kInk = IM_COL32(23, 35, 63, 255), kSoft = IM_COL32(62, 78, 112, 255), kWhite = IM_COL32(255, 255, 255, 255), kWarn = IM_COL32(168, 30, 20, 255);

void Frame(ImDrawList& list, const Area& p, const Box& box);
// A line of a list: purple, or orange when it is selected. `mark` is at its right end.
void Row(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& mark, bool selected);
// A rounded choice. `arrow` shows that a list opens from it.
void Pill(ImDrawList& list, const Area& p, const Box& box, const std::string& text, bool lit, bool selected, bool arrow = false);
// A button that does something. `extra` is smaller, after the text.
void Go(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& extra, bool selected);
// Where the player types: with a magnifying glass, and `hint` as long as there is no text.
void SearchBox(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& hint, bool selected);
// `first` and `shown` of `all` lines are in view.
void ScrollBar(ImDrawList& list, const Area& p, const Box& box, size_t first, size_t shown, size_t all);
// A button at the lower edge of the picture, beside the game's "Back", with the name of its key.
void Prompt(ImDrawList& list, const Area& p, const Box& box, const std::string& key, const std::string& text, bool selected);

} // namespace FsPanelArt
