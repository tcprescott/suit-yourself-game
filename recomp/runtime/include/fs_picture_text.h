// Text and panels of our own over the game's picture, with ImGui: party mode's join screen and the room browser use it.
// Sizes are 480ths of the height of the game's picture, as in the game's own layouts.
#pragma once

#include <imgui.h>
#include <optional>
#include <string>

namespace FsPictureText {

// The game's picture as part of the window, without black bars. Nothing while there is none.
struct Area {
    float middle, top;       // of the picture, in the window's pixels
    float unit;              // pixels in a 480th of its height
    float halfWidth;         // in units
    ImVec2 at(float x, float y) const { return {middle + x * unit, top + y * unit}; }    // x from the middle, y from the top
};
std::optional<Area> Picture();

// Call it between frames while something is to be written. Until the font is there, nothing is drawn.
void NeedFont();

// Text of a size in pixels, smaller when it would be wider than `most`. Returns its width. `thick` draws it heavier.
enum class Side { Left, Middle, Right };
float Write(ImDrawList& list, ImVec2 at, float size, ImU32 color, const std::string& text, float most, Side side = Side::Left, float thick = 0);
float Width(float size, const std::string& text);
// Whole words on lines of their own, centered around `middle`.
void WriteLines(ImDrawList& list, ImVec2 middle, float size, ImU32 color, const std::string& text, float most, float thick);
// The same from the left and downwards, on at most `lines` lines; the last one then ends in three dots. Returns their height.
float WriteParagraph(ImDrawList& list, ImVec2 at, float size, ImU32 color, const std::string& text, float most, size_t lines, float thick = 0);

} // namespace FsPictureText
