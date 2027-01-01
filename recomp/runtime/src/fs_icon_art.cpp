#include "fs_icon_art.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace FsIconArt {
namespace {
using Point = Line::Point;
struct Color { float r, g, b; };

constexpr Color kOutline{38, 34, 40}, kSide{150, 152, 162}, kTop{255, 255, 255}, kBottom{222, 224, 232},
                kInk{44, 40, 48}, kAccent{240, 92, 24};

// Letters as strokes, 10 units high with y down: M moves, L draws a line, Q a curve past a control point.
struct Letter { char name; const char* path; };
constexpr Letter kLetters[] = {
    {'A', "M0 10 L3.6 0 L7.2 10 M1.3 6.8 L5.9 6.8"},
    {'B', "M0 0 L0 10 L3.6 10 Q6.8 10 6.8 7.3 Q6.8 4.7 3.6 4.7 L0 4.7 M0 0 L3.3 0 Q6.1 0 6.1 2.35 Q6.1 4.7 3.3 4.7"},
    {'C', "M6.8 2 Q5.8 0 3.8 0 Q0 0 0 5 Q0 10 3.8 10 Q5.8 10 6.8 8"},
    {'D', "M0 0 L0 10 L2.6 10 Q6.9 10 6.9 5 Q6.9 0 2.6 0 L0 0"},
    {'E', "M5.8 0 L0 0 L0 10 L5.8 10 M0 4.8 L5 4.8"},
    {'F', "M5.6 0 L0 0 L0 10 M0 4.8 L4.8 4.8"},
    {'G', "M6.8 2 Q5.8 0 3.8 0 Q0 0 0 5 Q0 10 3.8 10 Q7 10 7 5.6 L4.2 5.6"},
    {'H', "M0 0 L0 10 M6.6 0 L6.6 10 M0 4.8 L6.6 4.8"},
    {'I', "M0 0 L0 10"},
    {'J', "M4.8 0 L4.8 7 Q4.8 10 2.4 10 Q0 10 0 7.4"},
    {'K', "M0 0 L0 10 M6.2 0 L0 6.2 M2.3 4 L6.6 10"},
    {'L', "M0 0 L0 10 L5.4 10"},
    {'M', "M0 10 L0 0 L4 6.4 L8 0 L8 10"},
    {'N', "M0 10 L0 0 L6.6 10 L6.6 0"},
    {'O', "M3.8 0 Q7.6 0 7.6 5 Q7.6 10 3.8 10 Q0 10 0 5 Q0 0 3.8 0"},
    {'P', "M0 10 L0 0 L3.6 0 Q6.6 0 6.6 2.9 Q6.6 5.8 3.6 5.8 L0 5.8"},
    {'Q', "M3.8 0 Q7.6 0 7.6 5 Q7.6 10 3.8 10 Q0 10 0 5 Q0 0 3.8 0 M4.8 7.2 L7.6 10.4"},
    {'R', "M0 10 L0 0 L3.6 0 Q6.6 0 6.6 2.8 Q6.6 5.6 3.6 5.6 L0 5.6 M3.6 5.6 L6.8 10"},
    {'S', "M6.1 1.8 Q5.2 0 3.2 0 Q0.3 0 0.3 2.5 Q0.3 4.4 3.2 4.9 Q6.5 5.4 6.5 7.4 Q6.5 10 3.2 10 Q0.9 10 0 8.1"},
    {'T', "M0 0 L7 0 M3.5 0 L3.5 10"},
    {'U', "M0 0 L0 6.2 Q0 10 3.4 10 Q6.8 10 6.8 6.2 L6.8 0"},
    {'V', "M0 0 L3.6 10 L7.2 0"},
    {'W', "M0 0 L2.4 10 L5 1.4 L7.6 10 L10 0"},
    {'X', "M0 0 L6.8 10 M6.8 0 L0 10"},
    {'Y', "M0 0 L3.5 5 L7 0 M3.5 5 L3.5 10"},
    {'Z', "M0 0 L6.4 0 L0 10 L6.4 10"},
    {'0', "M3.2 0 Q6.4 0 6.4 5 Q6.4 10 3.2 10 Q0 10 0 5 Q0 0 3.2 0"},
    {'1', "M0 2 L2.6 0 L2.6 10"},
    {'2', "M0 2.6 Q0.2 0 3 0 Q6 0 6 2.8 Q6 4.6 4 6.4 L0 10 L6.2 10"},
    {'3', "M0.2 1.6 Q1 0 3 0 Q5.8 0 5.8 2.4 Q5.8 4.7 2.6 4.7 Q6.3 4.7 6.3 7.3 Q6.3 10 3 10 Q0.8 10 0 8.2"},
    {'4', "M5 10 L5 0 L0 7 L6.8 7"},
    {'5', "M5.6 0 L0.8 0 L0.4 4.5 Q1.6 3.7 3.1 3.7 Q6.3 3.7 6.3 6.8 Q6.3 10 3 10 Q0.8 10 0 8.4"},
    {'6', "M5.4 0.8 Q4.6 0 3.6 0 Q0 0 0 6 Q0 10 3.2 10 Q6.3 10 6.3 6.9 Q6.3 4 3.3 4 Q0.9 4 0 6"},
    {'7', "M0 0 L6.2 0 L2 10"},
    {'8', "M3.2 4.7 Q0.4 4.7 0.4 2.35 Q0.4 0 3.2 0 Q6 0 6 2.35 Q6 4.7 3.2 4.7 Q6.5 4.7 6.5 7.35 Q6.5 10 3.2 10 Q0 10 0 7.35 "
          "Q0 4.7 3.2 4.7"},
    {'9', "M0.9 9.2 Q1.7 10 2.7 10 Q6.3 10 6.3 4 Q6.3 0 3.1 0 Q0 0 0 3.1 Q0 6 3 6 Q5.4 6 6.3 4"},
    {'-', "M0 5.5 L5 5.5"},
    {'=', "M0 3.7 L5.6 3.7 M0 7.3 L5.6 7.3"},
    {'+', "M0 5.5 L6 5.5 M3 2.5 L3 8.5"},
    {'*', "M0 3.8 L5.2 7.2 M5.2 3.8 L0 7.2 M2.6 2.5 L2.6 8.5"},
    {'/', "M0 10 L4.4 0"},
    {'\\', "M0 0 L4.4 10"},
    {'[', "M2.8 0 L0 0 L0 10 L2.8 10"},
    {']', "M0 0 L2.8 0 L2.8 10 L0 10"},
    {'<', "M5 1.6 L0 5 L5 8.4"},
    {'.', "M0 9.6 L0.1 9.6"},
    {',', "M0.9 9 L0 11.4"},
    {';', "M0.9 4.2 L1 4.2 M0.9 9 L0 11.4"},
    {'\'', "M0 0 L0 2.8"},
    {'`', "M0 0 L1.6 2.2"},
    {'#', "M2.4 0.4 L1.4 9.6 M5.6 0.4 L4.6 9.6 M0.2 3.4 L7 3.4 M0 6.8 L6.6 6.8"},
    {kEnter[0], "M10 0.5 L10 5.8 L0.6 5.8 M4.2 2.2 L0.6 5.8 L4.2 9.4"},
    {kBackspace[0], "M4 0.8 L13 0.8 L13 9.2 L4 9.2 L0 5 L4 0.8 M6 3 L10 7 M10 3 L6 7"},
    {kSpace[0], "M0 3.6 L0 7.6 L11 7.6 L11 3.6"},
    {kUp[0], "M4.5 10 L4.5 0.4 M0.4 4.5 L4.5 0.4 L8.6 4.5"},
    {kDown[0], "M4.5 0 L4.5 9.6 M0.4 5.5 L4.5 9.6 L8.6 5.5"},
    {kLeft[0], "M10 5 L0.4 5 M4.5 0.9 L0.4 5 L4.5 9.1"},
    {kRight[0], "M0 5 L9.6 5 M5.5 0.9 L9.6 5 L5.5 9.1"},
    {kCross[0], "M0.6 0.6 L9.4 9.4 M9.4 0.6 L0.6 9.4"},
    {kCircle[0], "M5 0 Q10 0 10 5 Q10 10 5 10 Q0 10 0 5 Q0 0 5 0"},
    {kSquare[0], "M0.6 0.6 L9.4 0.6 L9.4 9.4 L0.6 9.4 L0.6 0.6"},
    {kTriangle[0], "M5.2 0 L10.4 9 L0 9 L5.2 0"},
    {kStart[0], "M0 1.4 L10 1.4 M0 5 L10 5 M0 8.6 L10 8.6"},
    {kBack[0], "M0 0.4 L6.6 0.4 L6.6 6 L0 6 L0 0.4 M9.8 4 L9.8 9.6 L3.2 9.6"},
};

const Letter* Find(char name) {
    const auto it = std::ranges::find(kLetters, name, &Letter::name);
    return it == std::end(kLetters) ? nullptr : it;
}

// Adds a letter's strokes at x. Returns how wide it is.
float AddLetter(const Letter& letter, float x, std::vector<Line>& lines) {
    const char* p = letter.path;
    const auto number = [&p] {
        char* end = nullptr;
        const float value = std::strtof(p, &end);
        p = end;
        return value;
    };
    Point at{};
    float width = 0.0f;
    const auto point = [&] {
        const float px = number();
        const float py = number();
        width = std::max(width, px);
        return Point{x + px, py};
    };
    while (*p != '\0') {
        const char command = *p++;
        if (command == 'M') {
            at = point();
        } else if (command == 'L') {
            const Point to = point();
            lines.push_back({at, to});
            at = to;
        } else if (command == 'Q') {
            const Point control = point(), to = point(), from = at;
            constexpr int kSteps = 8;
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / kSteps, u = 1.0f - t;
                const Point next{u * u * from.x + 2 * u * t * control.x + t * t * to.x,
                                 u * u * from.y + 2 * u * t * control.y + t * t * to.y};
                lines.push_back({at, next});
                at = next;
            }
        }
    }
    return width;
}

// Distances are below 0 inside a shape.
float ToBox(Point p, Point middle, float halfWidth, float halfHeight, float radius) {
    const float x = std::abs(p.x - middle.x) - halfWidth + radius, y = std::abs(p.y - middle.y) - halfHeight + radius;
    return std::hypot(std::max(x, 0.0f), std::max(y, 0.0f)) + std::min(std::max(x, y), 0.0f) - radius;
}

float ToLine(Point p, const Line& line) {
    const float dx = line.b.x - line.a.x, dy = line.b.y - line.a.y;
    const float length = dx * dx + dy * dy;
    const float t = length == 0.0f ? 0.0f : std::clamp(((p.x - line.a.x) * dx + (p.y - line.a.y) * dy) / length, 0.0f, 1.0f);
    return std::hypot(p.x - line.a.x - t * dx, p.y - line.a.y - t * dy);
}

// Icons are laid out on 28 by 28 units, the room that the game leaves for a button.
constexpr float kUnits = 28.0f;

class Painter {
public:
    explicit Painter(int size) : picture(size, size), scale_(static_cast<float>(size) / kUnits) {}

    // Paints where `distance` is below 0, with soft edges. `color` may depend on the place.
    template <class Distance, class Paint>
    void Fill(Distance distance, Paint color) {
        uint8_t* out = picture.rgba.data();
        for (int y = 0; y < picture.height; ++y) {
            for (int x = 0; x < picture.width; ++x, out += 4) {
                const Point p{(static_cast<float>(x) + 0.5f) / scale_, (static_cast<float>(y) + 0.5f) / scale_};
                const float cover = std::clamp(0.5f - distance(p) * scale_, 0.0f, 1.0f);
                if (cover <= 0.0f) continue;
                const Color c = color(p);
                const float below = static_cast<float>(out[3]) / 255.0f * (1.0f - cover), alpha = cover + below;
                const auto mix = [&](float over, uint8_t under) {
                    return static_cast<uint8_t>(std::lround((over * cover + static_cast<float>(under) * below) / alpha));
                };
                out[0] = mix(c.r, out[0]);
                out[1] = mix(c.g, out[1]);
                out[2] = mix(c.b, out[2]);
                out[3] = static_cast<uint8_t>(std::lround(alpha * 255.0f));
            }
        }
    }
    template <class Distance>
    void Fill(Distance distance, Color color) { Fill(distance, [color](Point) { return color; }); }

    // Writes a label in the middle of `middle`, as large as fits.
    void Write(std::string_view label, Point middle, float maxWidth, float maxHeight, Color color) {
        std::vector<Line> lines;
        const float width = Strokes(label, lines);
        if (lines.empty()) return;
        // Long words become narrower than they are low, down to three quarters, and then smaller.
        const float thick = label.size() > 3 ? 1.9f : 2.3f;
        const float byHeight = (maxHeight - thick) / 10.0f, byWidth = (maxWidth - thick) / std::max(width, 0.1f);
        const float sx = std::min(byHeight, byWidth), sy = std::min(byHeight, sx / 0.75f);
        for (Line& line : lines) {
            for (Point* p : {&line.a, &line.b}) {
                p->x = middle.x + (p->x - width / 2) * sx;
                p->y = middle.y + (p->y - 5.0f) * sy;
            }
        }
        Fill([&](Point p) {
            float nearest = std::numeric_limits<float>::max();
            for (const Line& line : lines) nearest = std::min(nearest, ToLine(p, line));
            return nearest - thick / 2;
        }, color);
    }

    Picture picture;

private:
    float scale_;
};

Color Shade(Point p, float top, float bottom) {
    const float t = std::clamp((p.y - top) / (bottom - top), 0.0f, 1.0f);
    return {kTop.r + (kBottom.r - kTop.r) * t, kTop.g + (kBottom.g - kTop.g) * t, kTop.b + (kBottom.b - kTop.b) * t};
}

void DrawKey(Painter& paint, std::string_view label) {
    paint.Fill([](Point p) { return ToBox(p, {14, 14}, 13.8f, 13.2f, 5.5f); }, kOutline);
    paint.Fill([](Point p) { return ToBox(p, {14, 14}, 12.2f, 11.6f, 4.2f); }, kSide);
    paint.Fill([](Point p) { return ToBox(p, {14, 12.4f}, 12.2f, 10.0f, 4.2f); }, [](Point p) { return Shade(p, 2, 22); });
    const bool symbol = label.size() == 1 && label[0] < ' ';
    paint.Write(label, {14, 12.4f}, label.size() > 3 ? 21.5f : 19.0f, symbol ? 13.5f : label.size() == 1 ? 14.0f : 11.5f, kInk);
}

// A round button, or a wide one from the top edge of a controller.
void DrawPad(Painter& paint, std::string_view label, bool shoulder) {
    const float height = shoulder ? 9.6f : 13.4f, radius = shoulder ? 6.5f : 13.4f;
    paint.Fill([=](Point p) { return ToBox(p, {14, 14}, 13.4f, height, radius); }, kOutline);
    paint.Fill([=](Point p) { return ToBox(p, {14, 14}, 11.8f, height - 1.6f, radius - 1.6f); },
               [=](Point p) { return Shade(p, 14 - height, 14 + height); });
    const bool symbol = label.size() == 1 && label[0] < ' ';
    if (shoulder) paint.Write(label, {14, 14}, 18.0f, 11.5f, kInk);
    else paint.Write(label, {14, 14}, 15.0f, symbol ? 12.0f : 14.0f, kInk);
}

void DrawMouse(Painter& paint, int button) {
    constexpr float kSplit = 12.5f;    // the buttons are above it
    const auto body = [](Point p) { return ToBox(p, {14, 14}, 9.4f, 12.2f, 8.8f); };
    // Side buttons stick out on the left.
    if (button >= 4) {
        const Point at{4.4f, button == 4 ? 17.0f : 11.0f};
        paint.Fill([=](Point p) { return ToBox(p, at, 3.4f, 3.6f, 2.0f); }, kOutline);
        paint.Fill([=](Point p) { return ToBox(p, at, 2.0f, 2.2f, 1.0f); }, kAccent);
    }
    paint.Fill([=](Point p) { return body(p) - 1.6f; }, kOutline);
    paint.Fill(body, [](Point p) { return Shade(p, 2, 26); });
    if (button == 1 || button == 3) {
        const float side = button == 1 ? 1.0f : -1.0f;
        paint.Fill([=](Point p) { return std::max({body(p), p.y - kSplit, (p.x - 14) * side}); }, kAccent);
    }
    paint.Fill([=](Point p) { return std::max(body(p), std::abs(p.y - kSplit) - 0.7f); }, kOutline);
    paint.Fill([=](Point p) { return std::max({body(p), std::abs(p.x - 14) - 0.7f, p.y - kSplit}); }, kOutline);
    const bool wheel = button == 2;
    paint.Fill([=](Point p) { return ToBox(p, {14, 7.4f}, wheel ? 3.7f : 2.3f, wheel ? 4.7f : 3.4f, wheel ? 3.7f : 2.3f); }, kOutline);
    paint.Fill([=](Point p) { return ToBox(p, {14, 7.4f}, wheel ? 2.3f : 0.9f, wheel ? 3.3f : 2.0f, wheel ? 2.3f : 0.9f); },
               wheel ? kAccent : kBottom);
    if (button >= 4) paint.Write(button == 4 ? "4" : "5", {14, 19}, 9, 9, kInk);
}
} // namespace

float Strokes(std::string_view word, std::vector<Line>& lines) {
    float width = 0.0f;
    for (char name : word) {
        if (name == ' ') width += 3.0f;
        const Letter* letter = Find(name);
        if (letter == nullptr) continue;
        if (!lines.empty()) width += 3.4f;
        width += AddLetter(*letter, width, lines);
    }
    return width;
}

bool CanWrite(std::string_view label) {
    return !label.empty() && std::ranges::all_of(label, [](char name) { return Find(name) != nullptr; });
}

Picture Draw(const Icon& icon, int size) {
    Painter paint(size);
    if (icon.shape == Icon::Shape::Mouse) DrawMouse(paint, icon.button);
    else if (icon.shape == Icon::Shape::Key) DrawKey(paint, icon.label);
    else DrawPad(paint, icon.label, icon.shape == Icon::Shape::Shoulder);
    return std::move(paint.picture);
}

void Place(Picture& onto, const Picture& picture, int x, int y) {
    const int left = std::max(x, 0), right = std::min(x + picture.width, onto.width);
    if (left >= right) return;
    for (int row = std::max(y, 0); row < std::min(y + picture.height, onto.height); ++row) {
        std::memcpy(&onto.rgba[(static_cast<size_t>(row) * onto.width + left) * 4],
                    &picture.rgba[(static_cast<size_t>(row - y) * picture.width + left - x) * 4], static_cast<size_t>(right - left) * 4);
    }
}

} // namespace FsIconArt
