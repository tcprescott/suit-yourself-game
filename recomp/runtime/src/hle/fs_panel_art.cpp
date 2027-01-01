#include "fs_panel_art.h"

#include <algorithm>
#include <cmath>

namespace FsPanelArt {
namespace PanelArt {    // named, because the runtime's files are compiled together
using FsPictureText::Write;

constexpr ImU32 kOutline = IM_COL32(12, 16, 32, 255), kGold = IM_COL32(255, 178, 30, 255);

struct Shades { ImU32 top, bottom, edge, line; };
constexpr Shades kPurple{IM_COL32(134, 100, 238, 255), IM_COL32(88, 50, 192, 255), IM_COL32(54, 28, 142, 255), IM_COL32(205, 191, 255, 255)},
    kOrange{IM_COL32(255, 176, 84, 255), IM_COL32(231, 112, 52, 255), IM_COL32(176, 128, 14, 255), IM_COL32(255, 238, 194, 255)},
    kBlue{IM_COL32(56, 222, 220, 255), IM_COL32(14, 140, 188, 255), IM_COL32(10, 104, 136, 255), IM_COL32(166, 255, 246, 255)};

void Fill(ImDrawList& list, const Area& p, const Box& box, const Shades& shades) {
    const float u = p.unit;
    const ImVec2 from = p.at(box.left, box.top), to = p.at(box.right, box.bottom);
    list.AddRectFilled({from.x + u, from.y + 2 * u}, {to.x + u, to.y + 2 * u}, IM_COL32(10, 16, 40, 110), u);
    list.AddRectFilledMultiColor(from, to, shades.top, shades.top, shades.bottom, shades.bottom);
    list.AddRect(from, to, shades.edge, 0, 0, 1.4f * u);
    list.AddRect({from.x + 2.6f * u, from.y + 2.6f * u}, {to.x - 2.6f * u, to.y - 2.6f * u}, shades.line, u, 0, 0.8f * u);
}

// White with a dark edge, as on the game's buttons.
float WriteEdged(ImDrawList& list, const Area& p, float x, float y, float size, const std::string& text, float most, Side side) {
    const float u = p.unit, edge = 1.3f * u;
    const ImVec2 at = p.at(x, y);
    for (const auto [dx, dy] : {std::pair{-1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 1.0f}, {-0.7f, -0.7f}, {0.7f, -0.7f}, {-0.7f, 0.7f}, {0.7f, 0.7f}})
        Write(list, {at.x + dx * edge, at.y + dy * edge}, size * u, kOutline, text, most * u, side, 0.3f * u);
    return Write(list, at, size * u, kWhite, text, most * u, side, 0.3f * u) / u;
}

float Middle(const Box& box, float size) { return (box.top + box.bottom) / 2 - size * 0.56f; }    // where a line of text begins
} // namespace PanelArt
using namespace PanelArt;

void Frame(ImDrawList& list, const Area& p, const Box& box) {
    const float u = p.unit;
    const ImVec2 from = p.at(box.left, box.top), to = p.at(box.right, box.bottom);
    list.AddRectFilled({from.x, from.y + 4 * u}, {to.x, to.y + 4 * u}, IM_COL32(10, 16, 40, 100), 10 * u);
    list.AddRectFilled({from.x, from.y + 6 * u}, to, IM_COL32(91, 131, 242, 255), 10 * u);
    list.AddRectFilled(from, {to.x, to.y - 4 * u}, IM_COL32(240, 246, 255, 255), 10 * u);
    const ImVec2 a{from.x + 5.5f * u, from.y + 5.5f * u}, b{to.x - 5.5f * u, to.y - 6.5f * u};
    list.AddRectFilled(a, b, IM_COL32(178, 216, 238, 255), 6 * u);
    list.AddRectFilledMultiColor({a.x, a.y + 6 * u}, {b.x, b.y - 6 * u}, IM_COL32(207, 233, 244, 255), IM_COL32(207, 233, 244, 255), IM_COL32(150, 201, 236, 255), IM_COL32(150, 201, 236, 255));
    list.AddRectFilled({a.x, b.y - 6.5f * u}, b, IM_COL32(150, 201, 236, 255), 6 * u, ImDrawFlags_RoundCornersBottom);
    list.AddRectFilled(a, {b.x, a.y + 6.5f * u}, IM_COL32(207, 233, 244, 255), 6 * u, ImDrawFlags_RoundCornersTop);
    list.AddRect(a, b, IM_COL32(43, 58, 92, 130), 6 * u, 0, 1.3f * u);
}

void Row(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& mark, bool selected) {
    Fill(list, p, box, selected ? kOrange : kPurple);
    const float u = p.unit, inside = box.width() - 18;
    const float used = mark.empty() ? 0 : Write(list, p.at(box.right - 9, Middle(box, 10.5f)), 10.5f * u, selected ? kWhite : IM_COL32(227, 220, 255, 255), mark, inside / 2 * u, Side::Right, 0.15f * u) / u + 6;
    Write(list, p.at(box.left + 9, Middle(box, 13.5f)), 13.5f * u, kWhite, text, (inside - used) * u, Side::Left, 0.2f * u);
}

void Pill(ImDrawList& list, const Area& p, const Box& box, const std::string& text, bool lit, bool selected, bool arrow) {
    const float u = p.unit, round = box.height() / 2 * u;
    const ImVec2 from = p.at(box.left, box.top), to = p.at(box.right, box.bottom);
    list.AddRectFilled(from, to, lit ? IM_COL32(24, 172, 200, 255) : IM_COL32(72, 94, 146, 255), round);
    list.AddRectFilled(from, {to.x, from.y + (to.y - from.y) * 0.45f}, IM_COL32(255, 255, 255, lit ? 60 : 16), round, ImDrawFlags_RoundCornersTop);
    if (selected) list.AddRect({from.x - u, from.y - u}, {to.x + u, to.y + u}, kGold, round + u, 0, 2.6f * u);
    const float room = arrow ? 14.0f : 0.0f, size = std::min(13.0f, box.height() * 0.62f), middle = (box.left + box.right - room) / 2;
    const float width = Write(list, p.at(middle, Middle(box, size)), size * u, kWhite, text, (box.width() - 12 - room) * u, Side::Middle, 0.2f * u) / u;
    if (!arrow) return;
    const ImVec2 at = p.at(middle + width / 2 + 9, (box.top + box.bottom) / 2);
    list.AddTriangleFilled({at.x - 3.5f * u, at.y - 2 * u}, {at.x + 3.5f * u, at.y - 2 * u}, {at.x, at.y + 3 * u}, kWhite);
}

void Go(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& extra, bool selected) {
    Fill(list, p, box, selected ? kOrange : kBlue);
    const float u = p.unit, inside = box.width() - 14;
    float size = 15, small = 11.5f, gap = extra.empty() ? 0.0f : 6.0f;
    float first = FsPictureText::Width(size * u, text) / u, second = extra.empty() ? 0 : FsPictureText::Width(small * u, extra) / u;
    if (const float all = first + gap + second; all > inside) {
        const float less = inside / all;
        size *= less, small *= less, gap *= less, first *= less, second *= less;
    }
    const float left = (box.left + box.right - first - gap - second) / 2;
    WriteEdged(list, p, left, Middle(box, size), size, text, inside, Side::Left);
    if (!extra.empty()) WriteEdged(list, p, left + first + gap, Middle(box, small) + (size - small) * 0.3f, small, extra, inside, Side::Left);
}

void SearchBox(ImDrawList& list, const Area& p, const Box& box, const std::string& text, const std::string& hint, bool selected) {
    const float u = p.unit, round = box.height() / 2 * u, size = 13, y = Middle(box, size);
    const ImVec2 from = p.at(box.left, box.top), to = p.at(box.right, box.bottom);
    list.AddRectFilled(from, to, kWhite, round);
    list.AddRect(from, to, selected ? kGold : IM_COL32(118, 160, 190, 255), round, 0, (selected ? 2.6f : 1.6f) * u);
    const ImVec2 glass = p.at(box.left + 13, (box.top + box.bottom) / 2 - 1);
    list.AddCircle(glass, 4.2f * u, kSoft, 0, 1.7f * u);
    list.AddLine({glass.x + 3 * u, glass.y + 3 * u}, {glass.x + 6.5f * u, glass.y + 6.5f * u}, kSoft, 2.2f * u);
    const float left = box.left + 24, most = box.width() - 36;
    if (text.empty() && !selected) {
        Write(list, p.at(left, y), size * u, kSoft, hint, most * u, Side::Left, 0.15f * u);
        return;
    }
    const float width = Write(list, p.at(left, y), size * u, kInk, text, most * u, Side::Left, 0.2f * u) / u;
    if (std::fmod(ImGui::GetTime(), 1.0) < 0.6) list.AddLine(p.at(left + width + 1.5f, box.top + 5), p.at(left + width + 1.5f, box.bottom - 5), IM_COL32(231, 112, 52, 255), 1.3f * u);
}

void ScrollBar(ImDrawList& list, const Area& p, const Box& box, size_t first, size_t shown, size_t all) {
    if (all <= shown) return;
    const float u = p.unit, high = box.height(), knob = std::max(14.0f, high * static_cast<float>(shown) / static_cast<float>(all));
    const float top = box.top + (high - knob) * static_cast<float>(first) / static_cast<float>(all - shown), round = box.width() / 2 * u;
    list.AddRectFilled(p.at(box.left, box.top), p.at(box.right, box.bottom), IM_COL32(70, 89, 127, 130), round);
    list.AddRectFilled(p.at(box.left, top), p.at(box.right, top + knob), kWhite, round);
}

void Prompt(ImDrawList& list, const Area& p, const Box& box, const std::string& key, const std::string& text, bool selected) {
    const float u = p.unit, middle = (box.top + box.bottom) / 2;
    list.AddRectFilled(p.at(box.left, box.top), p.at(box.right, box.bottom), selected ? IM_COL32(231, 128, 52, 235) : IM_COL32(130, 153, 180, 230), box.height() / 2 * u);
    float left = box.left + 7;
    if (!key.empty()) {
        const float width = std::clamp(FsPictureText::Width(11.5f * u, key) / u + 8, 18.0f, 60.0f);
        const ImVec2 from = p.at(left, middle - 9), to = p.at(left + width, middle + 9);
        list.AddRectFilled(from, to, IM_COL32(236, 240, 246, 255), 3.5f * u);
        list.AddRect(from, to, IM_COL32(51, 58, 72, 255), 3.5f * u, 0, 1.4f * u);
        Write(list, p.at(left + width / 2, middle - 7.5f), 11.5f * u, IM_COL32(34, 34, 34, 255), key, (width - 4) * u, Side::Middle, 0.3f * u);
        left += width + 7;
    }
    WriteEdged(list, p, left, middle - 9.3f, 15, text, box.right - left - 9, Side::Left);
}

} // namespace FsPanelArt
