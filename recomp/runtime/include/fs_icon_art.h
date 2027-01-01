// Draws the pictures of keys, mouse and controller buttons that replace the Wii Remote's. All of it is drawn here from
// shapes, at any size, so there is no picture file and nothing from the game. It knows nothing about the game.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace FsIconArt {

struct Picture {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;    // 8 bits each, not multiplied by alpha

    Picture() = default;
    Picture(int w, int h) : width(w), height(h), rgba(static_cast<size_t>(w) * h * 4) {}
};

// What is on an icon. A key shows a word of a few letters or one of the symbols below.
struct Icon {
    enum class Shape { Key, Mouse, Round, Shoulder } shape = Shape::Key;
    std::string_view label;    // Key: "W", "ESC", or kEnter and so on. Round and Shoulder, on a controller: "A", "LB"
    int button = 0;            // Mouse: 1 left, 2 middle, 3 right, 4 and 5 at the side
};
inline constexpr std::string_view kEnter = "\x01", kBackspace = "\x02", kSpace = "\x03", kUp = "\x04", kDown = "\x05",
                                  kLeft = "\x06", kRight = "\x07",
                                  kCross = "\x08", kCircle = "\x09", kSquare = "\x0b", kTriangle = "\x0c",
                                  kStart = "\x0e", kBack = "\x0f";

// The strokes of a word, for text drawn as lines. Letters are 10 high with y down, and capitals only; anything
// unknown is left out. Returns the width.
struct Line { struct Point { float x, y; } a, b; };
float Strokes(std::string_view word, std::vector<Line>& lines);

// Whether every letter of a label can be drawn.
bool CanWrite(std::string_view label);
// A square icon with sides of `size` pixels.
Picture Draw(const Icon& icon, int size);
// Puts a picture in another, replacing what is there.
void Place(Picture& onto, const Picture& picture, int x, int y);

} // namespace FsIconArt
