#include "art.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "boardfile/event_cards.h"

namespace boardeditor::art {

using boardfile::SquareType;

namespace {

constexpr float kPi = 3.14159265f;

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }

ImU32 rgb(int hex, int alpha = 255) {
    return IM_COL32(hex >> 16 & 255, hex >> 8 & 255, hex & 255, alpha);
}

constexpr int kSpade = 0x2f7fe0;
constexpr int kHeart = 0xec5f9c;
constexpr int kDiamond = 0xe9b400;
constexpr int kClub = 0x25a94b;

// Shapes are laid out in a box from -1 to 1 around the middle of a square.
class Pen {
public:
    Pen(ImDrawList* dl, ImVec2 middle, float radius) : dl_(dl), m_(middle), r_(radius) {}

    ImVec2 at(float x, float y) const { return {m_.x + x * r_, m_.y + y * r_}; }
    float len(float v) const { return v * r_; }

    void rect(float x0, float y0, float x1, float y1, ImU32 c, float round = 0) {
        dl_->AddRectFilled(at(x0, y0), at(x1, y1), c, len(round));
    }
    void circle(float x, float y, float r, ImU32 c) { dl_->AddCircleFilled(at(x, y), len(r), c); }
    void ring(float x, float y, float r, ImU32 c, float w) {
        dl_->AddCircle(at(x, y), len(r), c, 0, len(w));
    }
    void line(float x0, float y0, float x1, float y1, ImU32 c, float w) {
        dl_->AddLine(at(x0, y0), at(x1, y1), c, len(w));
    }
    void tri(float x0, float y0, float x1, float y1, float x2, float y2, ImU32 c) {
        dl_->AddTriangleFilled(at(x0, y0), at(x1, y1), at(x2, y2), c);
    }
    void arrow(float x, float y, float size, bool up, ImU32 c) {
        const float s = up ? 1.0f : -1.0f;
        tri(x, y - size * s, x + size * 0.85f, y, x - size * 0.85f, y, c);
        rect(x - size * 0.36f, up ? y - 0.02f : y - size * 0.9f, x + size * 0.36f,
             up ? y + size * 0.9f : y + 0.02f, c);
    }
    void suit(int which, float x, float y, float s, ImU32 c) {
        switch (which) {
        case 0: // spade
            circle(x - s * 0.42f, y + s * 0.18f, s * 0.44f, c);
            circle(x + s * 0.42f, y + s * 0.18f, s * 0.44f, c);
            tri(x, y - s, x + s * 0.80f, y - s * 0.02f, x - s * 0.80f, y - s * 0.02f, c);
            rect(x - s * 0.4f, y - s * 0.1f, x + s * 0.4f, y + s * 0.4f, c);
            tri(x, y + s * 0.1f, x + s * 0.4f, y + s, x - s * 0.4f, y + s, c);
            break;
        case 1: // heart
            circle(x - s * 0.43f, y - s * 0.35f, s * 0.50f, c);
            circle(x + s * 0.43f, y - s * 0.35f, s * 0.50f, c);
            tri(x - s * 0.86f, y - s * 0.09f, x + s * 0.86f, y - s * 0.09f, x, y + s * 0.95f, c);
            rect(x - s * 0.3f, y - s * 0.35f, x + s * 0.3f, y, c);
            break;
        case 2: // diamond
            tri(x, y - s, x + s * 0.72f, y, x - s * 0.72f, y, c);
            tri(x, y + s, x - s * 0.72f, y, x + s * 0.72f, y, c);
            break;
        default: // club
            circle(x, y - s * 0.48f, s * 0.42f, c);
            circle(x - s * 0.48f, y + s * 0.2f, s * 0.42f, c);
            circle(x + s * 0.48f, y + s * 0.2f, s * 0.42f, c);
            circle(x, y, s * 0.3f, c);
            tri(x, y, x + s * 0.38f, y + s, x - s * 0.38f, y + s, c);
        }
    }

private:
    ImDrawList* dl_;
    ImVec2 m_;
    float r_;
};

struct Ground {
    int top, bottom;
};

Ground ground(SquareType t) {
    switch (t) {
    case SquareType::Property: return {0x6d7480, 0x4b525e};
    case SquareType::Bank: return {0xffd85a, 0xe39a12};
    case SquareType::Venture: return {0x9a6cf0, 0x5a34b8};
    case SquareType::Spade:
    case SquareType::ChangeOfSuitSpade: return {0xd8e9ff, 0x9cc4f6};
    case SquareType::Heart:
    case SquareType::ChangeOfSuitHeart: return {0xffe0ee, 0xf9b2d0};
    case SquareType::Diamond:
    case SquareType::ChangeOfSuitDiamond: return {0xfff5c8, 0xf6dc7c};
    case SquareType::Club:
    case SquareType::ChangeOfSuitClub: return {0xd9f7dc, 0x9bdca8};
    case SquareType::TakeABreak: return {0x3d56a8, 0x1f2f6c};
    case SquareType::Boon: return {0xb4f07a, 0x58b52e};
    case SquareType::Boom: return {0xffc25a, 0xef6f1e};
    case SquareType::Stockbroker: return {0x3fc5c0, 0x137f8c};
    case SquareType::RollOn: return {0xff8a7a, 0xd63a3a};
    case SquareType::Arcade: return {0xff7ad0, 0xb428a0};
    case SquareType::Switch: return {0xc9d3e0, 0x8695aa};
    case SquareType::Cannon: return {0x7f8ea6, 0x465266};
    case SquareType::BackStreetA:
    case SquareType::BackStreetB:
    case SquareType::BackStreetC:
    case SquareType::BackStreetD:
    case SquareType::BackStreetE: return {0x5b4a8c, 0x32265a};
    case SquareType::LiftStart:
    case SquareType::LiftEnd: return {0xa7e4f5, 0x4aa7cc};
    case SquareType::Magmalice: return {0x8a3320, 0x4e160e};
    case SquareType::Event: return {0xa88ce4, 0x6a3fb4};
    case SquareType::VacantPlot: return {0xc9a06a, 0x9a7240};
    default: return {0xdfe6ee, 0xaab6c4}; // alleys
    }
}

int doorColor(SquareType t) {
    switch (t) {
    case SquareType::OneWayAlleyDoorA: return 0x2f7fe0;
    case SquareType::OneWayAlleyDoorB: return 0xe04040;
    case SquareType::OneWayAlleyDoorC: return 0xe9b400;
    case SquareType::OneWayAlleyDoorD: return 0x25a94b;
    default: return 0x7a8696;
    }
}

void letter(ImDrawList* dl, const Fonts& f, const Pen& p, float size, const char* s,
            ImU32 color = kWhite, ImU32 edge = kInk) {
    centered(dl, f.large, p.len(size), p.at(0, 0), s, color, p.len(0.09f), edge);
}

void sign(ImDrawList* dl, const Fonts& f, Pen& p, const boardfile::Square& s) {
    // A wooden price board on two posts.
    p.rect(-0.50f, 0.1f, -0.36f, 0.72f, rgb(0x5a3015));
    p.rect(0.36f, 0.1f, 0.50f, 0.72f, rgb(0x5a3015));
    p.rect(-0.82f, -0.46f, 0.82f, 0.34f, rgb(0x4a2610), 0.08f);
    gradientBox(dl, p.at(-0.77f, -0.41f), p.at(0.77f, 0.27f), p.len(0.06f), rgb(0xb0693a),
                rgb(0x8a4a24));
    p.line(-0.77f, -0.18f, 0.77f, -0.18f, rgb(0x6d3718, 150), 0.03f);
    p.line(-0.77f, 0.05f, 0.77f, 0.05f, rgb(0x6d3718, 150), 0.03f);
    char value[8];
    std::snprintf(value, sizeof value, "%d", s.value);
    const float size = s.value > 999 ? 0.56f : 0.68f;
    centered(dl, f.large, p.len(size), p.at(0, -0.07f), value, kWhite, p.len(0.05f),
             rgb(0x3a1c0a));
}

// What the card is about, like the square in the game (recomp/runtime/src/fs_event_art.cpp), and its number.
void event(ImDrawList* dl, const Fonts& f, Pen& p, const boardfile::Square& s) {
    using boardfile::EventKind;
    switch (boardfile::eventCard(s.param).kind) {
    case EventKind::Gold:
        for (const float x : {-0.36f, 0.16f}) {
            const float y = 0.06f + (x + 0.36f) * 0.7f;
            p.circle(x, y, 0.40f, kInk);
            p.circle(x, y, 0.33f, rgb(0xffcf2e));
            p.ring(x, y, 0.19f, rgb(0xc98a00), 0.07f);
        }
        break;
    case EventKind::Warp:
        p.circle(-0.05f, -0.10f, 0.52f, kInk);
        p.tri(-0.54f, 0.08f, 0.44f, 0.08f, -0.05f, 0.88f, kInk);
        p.circle(-0.05f, -0.10f, 0.44f, rgb(0xff5a4d));
        p.tri(-0.45f, 0.08f, 0.35f, 0.08f, -0.05f, 0.74f, rgb(0xff5a4d));
        p.circle(-0.05f, -0.10f, 0.18f, kWhite);
        break;
    case EventKind::Move:
        p.rect(-0.66f, -0.40f, 0.44f, 0.70f, kInk, 0.2f);
        p.rect(-0.58f, -0.32f, 0.36f, 0.62f, kWhite, 0.14f);
        for (const float x : {-0.35f, 0.13f})
            for (const float y : {-0.09f, 0.39f}) p.circle(x, y, 0.10f, kInk);
        p.circle(-0.11f, 0.15f, 0.12f, rgb(0xe0243a));
        break;
    case EventKind::Shops:
        p.rect(-0.55f, 0.0f, 0.45f, 0.72f, kInk);
        p.rect(-0.47f, 0.0f, 0.37f, 0.64f, rgb(0xfff3d6));
        p.rect(-0.19f, 0.24f, 0.09f, 0.64f, rgb(0x8a4b22));
        p.tri(-0.05f, -0.66f, 0.74f, 0.10f, -0.84f, 0.10f, kInk);
        p.tri(-0.05f, -0.54f, 0.54f, 0.03f, -0.64f, 0.03f, rgb(0xef4f45));
        break;
    case EventKind::Stocks:
        p.rect(-0.66f, 0.28f, -0.34f, 0.7f, kWhite);
        p.rect(-0.22f, 0.02f, 0.10f, 0.7f, kWhite);
        p.rect(0.22f, -0.24f, 0.54f, 0.7f, kWhite);
        break;
    case EventKind::Suits: {
        const int colors[] = {kSpade, kHeart, kDiamond, kClub};
        for (int i = 0; i < 4; ++i) {
            const float x = i % 2 ? 0.26f : -0.40f, y = i / 2 ? 0.50f : -0.16f;
            p.circle(x, y, 0.31f, kWhite);
            p.suit(i, x, y, 0.20f, rgb(colors[i]));
        }
        break;
    }
    case EventKind::Arcade:
        p.rect(-0.13f, -0.1f, 0.03f, 0.4f, kWhite);
        p.rect(-0.66f, 0.32f, 0.56f, 0.70f, kInk, 0.14f);
        p.rect(-0.58f, 0.40f, 0.48f, 0.62f, rgb(0x3f66e0), 0.08f);
        p.circle(-0.05f, -0.18f, 0.32f, kInk);
        p.circle(-0.05f, -0.18f, 0.25f, rgb(0xff3b47));
        break;
    case EventKind::Other:
        letter(dl, f, p, 1.5f, "!");
        break;
    }
    if (s.param == 0) return; // no card yet, as on the button that adds one
    char number[8];
    std::snprintf(number, sizeof number, "%d", s.param);
    p.circle(0.58f, -0.58f, 0.37f, kWhite);
    p.circle(0.58f, -0.58f, 0.32f, rgb(0x5a34b8));
    centered(dl, f.large, p.len(s.param > 99 ? 0.34f : 0.44f), p.at(0.58f, -0.58f), number, kWhite);
}

void icon(ImDrawList* dl, const Fonts& f, Pen& p, const boardfile::Square& s) {
    const int t = static_cast<int>(s.type);
    switch (s.type) {
    case SquareType::Property:
        sign(dl, f, p, s);
        break;
    case SquareType::Bank:
        p.tri(0, -0.72f, 0.74f, -0.28f, -0.74f, -0.28f, kWhite);
        for (float x : {-0.5f, -0.13f, 0.24f}) p.rect(x, -0.2f, x + 0.26f, 0.38f, kWhite);
        p.rect(-0.7f, 0.42f, 0.7f, 0.62f, kWhite, 0.03f);
        break;
    case SquareType::Venture:
        letter(dl, f, p, 1.5f, "?", rgb(0xffe25a));
        break;
    case SquareType::Spade:
        p.suit(0, 0, 0, 0.66f, rgb(kSpade));
        break;
    case SquareType::Heart:
        p.suit(1, 0, 0, 0.66f, rgb(kHeart));
        break;
    case SquareType::Diamond:
        p.suit(2, 0, 0, 0.72f, rgb(kDiamond));
        break;
    case SquareType::Club:
        p.suit(3, 0, 0, 0.66f, rgb(kClub));
        break;
    case SquareType::ChangeOfSuitSpade:
    case SquareType::ChangeOfSuitHeart:
    case SquareType::ChangeOfSuitDiamond:
    case SquareType::ChangeOfSuitClub: {
        // The suit it shows now, and an arrow around it.
        const int suit = t - static_cast<int>(SquareType::ChangeOfSuitSpade);
        const int colors[] = {kSpade, kHeart, kDiamond, kClub};
        const ImU32 c = rgb(colors[suit]);
        dl->PathArcTo(p.at(0, 0), p.len(0.68f), -kPi * 0.3f, kPi * 1.35f, 32);
        dl->PathStroke(c, 0, p.len(0.12f));
        p.tri(0.10f, -0.56f, 0.56f, -0.88f, 0.60f, -0.34f, c);
        p.suit(suit, 0, 0, 0.40f, c);
        break;
    }
    case SquareType::TakeABreak:
        p.circle(0.02f, 0, 0.58f, rgb(0xffe88a));
        p.circle(0.30f, -0.16f, 0.50f, rgb(0x32478f));
        text(dl, f.large, p.len(0.52f), p.at(0.16f, -0.56f), "z", kWhite);
        break;
    case SquareType::Boon:
        p.arrow(0, 0, 0.62f, true, kWhite);
        break;
    case SquareType::Boom:
        p.arrow(-0.34f, 0, 0.56f, true, kWhite);
        p.arrow(0.34f, 0, 0.56f, true, kWhite);
        break;
    case SquareType::Stockbroker:
        p.rect(-0.62f, 0.12f, -0.30f, 0.6f, kWhite);
        p.rect(-0.16f, -0.18f, 0.16f, 0.6f, kWhite);
        p.rect(0.30f, -0.56f, 0.62f, 0.6f, kWhite);
        break;
    case SquareType::RollOn:
        p.rect(-0.54f, -0.54f, 0.54f, 0.54f, kWhite, 0.18f);
        for (float x : {-0.28f, 0.28f})
            for (float y : {-0.28f, 0.28f}) p.circle(x, y, 0.12f, rgb(0xb02020));
        p.circle(0, 0, 0.12f, rgb(0xb02020));
        break;
    case SquareType::Arcade:
        letter(dl, f, p, 1.5f, "7", rgb(0xffe25a));
        break;
    case SquareType::Switch:
        p.circle(0, 0.1f, 0.62f, rgb(0x4e5a6c));
        p.circle(0, 0.0f, 0.54f, rgb(0xe04040));
        p.circle(-0.12f, -0.16f, 0.18f, rgb(0xff9a8c));
        break;
    case SquareType::Cannon:
        dl->AddLine(p.at(-0.3f, 0.25f), p.at(0.55f, -0.5f), rgb(0x1d2430), p.len(0.5f));
        p.circle(-0.3f, 0.25f, 0.32f, rgb(0x1d2430));
        p.circle(-0.22f, 0.46f, 0.26f, rgb(0xc98a3c));
        p.circle(-0.22f, 0.46f, 0.09f, rgb(0x5a3015));
        break;
    case SquareType::BackStreetA:
    case SquareType::BackStreetB:
    case SquareType::BackStreetC:
    case SquareType::BackStreetD:
    case SquareType::BackStreetE: {
        p.circle(0, 0, 0.72f, rgb(0x9b7df0));
        p.circle(0, 0, 0.58f, rgb(0x20143e));
        const char name[] = {static_cast<char>('A' + t - 0x14), 0};
        letter(dl, f, p, 0.9f, name);
        break;
    }
    case SquareType::OneWayAlleyDoorA:
    case SquareType::OneWayAlleyDoorB:
    case SquareType::OneWayAlleyDoorC:
    case SquareType::OneWayAlleyDoorD:
    case SquareType::OneWayAlleyEnd: {
        const ImU32 c = rgb(doorColor(s.type));
        p.rect(-0.46f, -0.7f, 0.46f, 0.7f, rgb(0x3a4452), 0.1f);
        if (s.type == SquareType::OneWayAlleyEnd) {
            p.rect(-0.34f, -0.58f, 0.34f, 0.7f, rgb(0x0f141c), 0.06f);
            p.arrow(0, 0.1f, 0.34f, false, kWhite);
        } else {
            p.rect(-0.34f, -0.58f, 0.34f, 0.7f, c, 0.06f);
            p.circle(0.2f, 0.1f, 0.07f, kWhite);
        }
        break;
    }
    case SquareType::LiftStart:
        p.arrow(-0.26f, -0.06f, 0.42f, true, kWhite);
        p.arrow(0.30f, 0.06f, 0.42f, false, kWhite);
        break;
    case SquareType::LiftEnd:
        p.arrow(0, -0.05f, 0.46f, false, kWhite);
        p.rect(-0.5f, 0.52f, 0.5f, 0.66f, kWhite);
        break;
    case SquareType::Magmalice:
        p.circle(0, 0.22f, 0.44f, rgb(0xff7a1e));
        p.tri(0.08f, -0.78f, 0.43f, 0.18f, -0.43f, 0.18f, rgb(0xff7a1e));
        p.circle(0, 0.32f, 0.24f, rgb(0xffe25a));
        p.tri(0.04f, -0.2f, 0.23f, 0.28f, -0.23f, 0.28f, rgb(0xffe25a));
        break;
    case SquareType::Event:
        event(dl, f, p, s);
        break;
    case SquareType::VacantPlot:
        for (int i = 0; i < 4; ++i) {
            const float x = -0.55f + 0.32f * static_cast<float>(i);
            p.rect(x, -0.55f, x + 0.16f, -0.47f, kWhite);
            p.rect(x, 0.47f, x + 0.16f, 0.55f, kWhite);
            p.rect(-0.55f, x, -0.47f, x + 0.16f, kWhite);
            p.rect(0.47f, x, 0.55f, x + 0.16f, kWhite);
        }
        p.rect(-0.07f, -0.26f, 0.07f, 0.26f, kWhite);
        p.rect(-0.26f, -0.07f, 0.26f, 0.07f, kWhite);
        break;
    default:
        letter(dl, f, p, 1.2f, "!");
    }
}

} // namespace

ImU32 districtColor(int d) {
    static const int colors[] = {0xe8453c, 0x35b4f2, 0xf5a81c, 0x4cc94a, 0x4f63ec, 0xf58ab8,
                                 0x9a45c4, 0xf0e04a, 0x1f8a5a, 0xb99cf5, 0xf07840, 0x27c9b8};
    return d >= 0 && d < 12 ? rgb(colors[d]) : rgb(0x9aa4b0);
}

ImU32 mix(ImU32 a, ImU32 b, float t) {
    const auto part = [&](int shift) {
        const float x = static_cast<float>(a >> shift & 255);
        const float y = static_cast<float>(b >> shift & 255);
        return static_cast<ImU32>(x + (y - x) * t + 0.5f) << shift;
    };
    return part(0) | part(8) | part(16) | part(24);
}

ImU32 fade(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(static_cast<float>(color >> 24) * alpha);
    return (color & 0x00ffffff) | a << 24;
}

void text(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, const char* s, ImU32 color,
          float outline, ImU32 outlineColor) {
    if (outline > 0.4f) {
        const int steps = outline > 2.5f ? 16 : 8;
        for (int i = 0; i < steps; ++i) {
            const float angle = 2 * kPi * static_cast<float>(i) / static_cast<float>(steps);
            dl->AddText(font, size, pos + ImVec2(std::cos(angle) * outline, std::sin(angle) * outline),
                        outlineColor, s);
        }
    }
    dl->AddText(font, size, pos, color, s);
}

void centered(ImDrawList* dl, ImFont* font, float size, ImVec2 middle, const char* s, ImU32 color,
              float outline, ImU32 outlineColor) {
    const ImVec2 box = font->CalcTextSizeA(size, FLT_MAX, 0, s);
    text(dl, font, size, {std::floor(middle.x - box.x / 2), std::floor(middle.y - box.y / 2)}, s,
         color, outline, outlineColor);
}

void gradientBox(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, ImU32 top, ImU32 bottom) {
    const int first = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, kWhite, radius);
    const float height = std::max(1.0f, b.y - a.y);
    for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float t = std::clamp((v.pos.y - a.y) / height, 0.0f, 1.0f);
        // Keep the soft edge that the shape was drawn with.
        const float alpha = static_cast<float>(v.col >> 24) / 255;
        v.col = fade(mix(top, bottom, t), alpha);
    }
}

void glossy(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius, Look look) {
    const float u = std::clamp((b.y - a.y) / 56, 0.5f, 2.0f);
    int edge = 0x0f6aa8, light = 0x2cc4ee, dark = 0x0a78c0, line = 0x8fe2fb;
    if (look == Look::Gold) edge = 0xc98a00, light = 0xffe04a, dark = 0xf5a000, line = 0xfff3b0;
    if (look == Look::Orange) edge = 0xb4500c, light = 0xffa63c, dark = 0xe8620e, line = 0xffd9a8;
    if (look == Look::Off) edge = 0x5f6c7c, light = 0x98a4b3, dark = 0x7a8796, line = 0xb6c0cc;
    dl->AddRectFilled({a.x + u, a.y + 3 * u}, {b.x + u, b.y + 3 * u}, IM_COL32(0, 0, 0, 90), radius);
    gradientBox(dl, a, b, radius, rgb(line), rgb(edge));
    const float t = 2.5f * u;
    gradientBox(dl, {a.x + t, a.y + t}, {b.x - t, b.y - t}, std::max(0.0f, radius - t), rgb(light),
                rgb(dark));
    dl->AddRect({a.x + 2 * t, a.y + 2 * t}, {b.x - 2 * t, b.y - 2 * t}, rgb(line, 150),
                std::max(0.0f, radius - 2 * t), 0, u);
}

void square(ImDrawList* dl, const Fonts& fonts, ImVec2 pos, float size,
            const boardfile::Square& s) {
    const float u = size / 64;
    const ImVec2 end = pos + ImVec2(size, size);
    const float round = 7 * u;
    // A light stone slab with some depth, like the squares on the game's boards.
    dl->AddRectFilled(pos + ImVec2(u, 4 * u), end + ImVec2(u, 4 * u), IM_COL32(0, 0, 0, 110), round);
    dl->AddRectFilled(pos + ImVec2(0, 2 * u), end + ImVec2(0, 2 * u), rgb(0xa99d86), round);
    gradientBox(dl, pos, end, round, rgb(0xffffff), rgb(0xe3dccb));
    ImVec2 a = pos + ImVec2(4 * u, 4 * u);
    ImVec2 b = end + ImVec2(-4 * u, -4 * u);
    if (s.hasDistrict()) {
        const ImU32 c = districtColor(s.param);
        gradientBox(dl, a, b, 5 * u, mix(c, kWhite, 0.18f), mix(c, kInk, 0.18f));
        a = a + ImVec2(5 * u, 5 * u);
        b = b + ImVec2(-5 * u, -5 * u);
    }
    Ground g = ground(s.type);
    if (s.type == SquareType::Event && boardfile::eventCard(s.param).costs) g = {0xe07a80, 0xa8242f};
    gradientBox(dl, a, b, 4 * u, rgb(g.top), rgb(g.bottom));

    const ImVec2 middle = pos + ImVec2(size / 2, size / 2);
    Pen pen(dl, middle, s.hasDistrict() ? size * 0.36f : size * 0.43f);
    icon(dl, fonts, pen, s);

    if (s.hasDistrict() && size > 30) {
        const char name[] = {s.param < 12 ? static_cast<char>('A' + s.param) : '?', 0};
        const ImVec2 tag = pos + ImVec2(12 * u, 12 * u);
        dl->AddCircleFilled(tag, 9 * u, kWhite);
        dl->AddCircleFilled(tag, 7.5f * u, mix(districtColor(s.param), kInk, 0.12f));
        centered(dl, fonts.normal, 12 * u, tag, name, kWhite, u * 0.8f);
    }
    if (s.type == SquareType::Property && size > 44) {
        char price[8];
        std::snprintf(price, sizeof price, "%d", s.price);
        centered(dl, fonts.normal, 11 * u, pos + ImVec2(size / 2, size - 14.5f * u), price, kWhite,
                 1.2f * u);
    }
}

} // namespace boardeditor::art
