// Short lines over the picture of a match: a name plate in the game's own font, with a coloured tag that says who or
// what the line is about. For pauses, news, the time limit, chat. Draw them where the menu bar is drawn, every frame.
//
// Places and sizes are parts of the game's picture, which is 480 high whatever the window's size, without black bars.
// Texts may come from strangers: they are drawn exactly as they are, and a letter that no font has becomes "?".
#pragma once

#include <cstdint>
#include <string>

struct ImDrawList;

namespace FsMatchLines {

constexpr uint32_t Color(uint8_t red, uint8_t green, uint8_t blue) { return 0xFF000000u | static_cast<uint32_t>(blue) << 16 | static_cast<uint32_t>(green) << 8 | red; }
constexpr uint32_t kNeutral = Color(120, 126, 150), kPause = Color(226, 140, 10), kTime = Color(232, 0, 16);
// The color that this seat (0 to 3) has in the match, or the neutral one without a match.
uint32_t SeatColor(int seat);

struct Line {
    std::string tag, text;
    uint32_t color = kNeutral;
};

// Whether there is a picture to draw on, and how wide it is.
bool Shown(float& width);
// How much of the picture's top a menu bar covers that is this high, in the window's units.
float Covered(float menuBar);
// How high the line is when it may be this wide. Lines stack with kGap between them.
constexpr float kGap = 4;
float Height(const Line& line, float widest, int rows = 4);
// `y` is the top. `place` is where `x` is in the line: 0 for its left end, 0.5 for its middle, 1 for its right end.
// What doesn't fit into the rows is left out. Returns the height.
float Draw(ImDrawList& list, const Line& line, float x, float y, float place, float widest, float alpha = 1, int rows = 4);
// An eye with a number: how many people watch. `right` and `y` are its upper right corner.
void DrawEye(ImDrawList& list, int count, float right, float y);
// How wide this is in the game's font.
float Width(const std::string& text, float height);
// A small phone, for a player who plays with one. `x` and `y` are its upper left corner.
void DrawPhone(ImDrawList& list, float x, float y, float width);
// How many phones play (left out below 0), with a key and what it does, in the shape of the game's own hints such as "View board". Returns its width.
constexpr float kSignHigh = 19;
float DrawPhones(ImDrawList& list, int count, const std::string& key, const std::string& text, float right, float y);
// A dark panel like the one behind the board's small map, and text on it whose middle is at `x`. It is made smaller when
// it is wider than `widest`, or goes on in the next of `rows`. Returns the height.
constexpr uint32_t kMapPanel = 0xE1160E0A, kMenuPanel = 0xF08A5C42;    // the second is like the unlit choices in the menus
void DrawPanel(ImDrawList& list, float x, float y, float width, float height, uint32_t color = kMapPanel);
float DrawText(ImDrawList& list, const std::string& text, float x, float y, float widest, float size = 16, int rows = 1);

} // namespace FsMatchLines
