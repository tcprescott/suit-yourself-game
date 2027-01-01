// See fs_match_lines.h. The font is read from the player's disc (files/font/font_Alps.brfnt) and only ever goes to the
// graphics card. Never save or ship it. Without it the menus' font takes its place.
#include "fs_match_lines.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <vector>

#include <aurora/imgui.h>
#include <imgui.h>

#include "fs_online_match.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace FsMatchLines {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace lines {

constexpr float kTextSize = 16, kRow = 16.5f, kAbove = 3.2f, kPlate = 23, kSlant = 11, kEdge = 1.6f, kRound = 3;
constexpr float kTagLeft = 7, kTagRight = 4, kTextLeft = 14, kTextRight = 10;
constexpr ImU32 kBody = IM_COL32(8, 8, 34, 236);

struct Glyph {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;      // in the texture
    float left = 0, width = 0, advance = 0;    // for text of height 1
};

struct GameFont {
    ImTextureID texture = 0;
    std::unordered_map<uint32_t, Glyph> glyphs;
};

// Reads the font (RFNT). Its sheets are IA8: a byte of alpha and one of brightness, in tiles of 4 by 4.
GameFont Read() {
    GameFont font;
    std::ifstream file(RuntimeConfigFile::ResolvedDvdRoot() / "files" / "font" / "font_Alps.brfnt", std::ios::binary);
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(file), {}};
    const auto big = [&](std::size_t at, int count) {    // 0 beyond the end
        uint32_t value = 0;
        for (int i = 0; i < count; ++i) value = value << 8 | (at + static_cast<std::size_t>(i) < data.size() ? data[at + static_cast<std::size_t>(i)] : 0u);
        return value;
    };
    constexpr uint32_t kRfnt = 0x52464E54, kTglp = 0x54474C50, kCwdh = 0x43574448, kCmap = 0x434D4150;
    if (big(0, 4) != kRfnt) return font;

    uint32_t cellWidth = 0, cellHeight = 0, sheetSize = 0, sheets = 0, format = 0, across = 0, down = 0, sheetWidth = 0, sheetHeight = 0, image = 0;
    std::vector<std::array<int, 3>> widths;    // left, width, advance
    std::unordered_map<uint32_t, uint32_t> numbers;
    for (std::size_t at = big(12, 2); at + 8 <= data.size();) {
        const uint32_t kind = big(at, 4), size = big(at + 4, 4);
        if (size < 8) break;
        if (kind == kTglp) {
            cellWidth = big(at + 8, 1), cellHeight = big(at + 9, 1), sheetSize = big(at + 12, 4), sheets = big(at + 16, 2), format = big(at + 18, 2);
            across = big(at + 20, 2), down = big(at + 22, 2), sheetWidth = big(at + 24, 2), sheetHeight = big(at + 26, 2), image = big(at + 28, 4);
        } else if (kind == kCwdh) {
            const uint32_t first = big(at + 8, 2), last = big(at + 10, 2);
            for (uint32_t i = first; i <= last && widths.size() < 4096; ++i) {
                const std::size_t from = at + 16 + (i - first) * 3;
                widths.push_back({static_cast<int8_t>(big(from, 1)), static_cast<int>(big(from + 1, 1)), static_cast<int8_t>(big(from + 2, 1))});
            }
        } else if (kind == kCmap) {
            const uint32_t first = big(at + 8, 2), last = big(at + 10, 2), way = big(at + 12, 2);
            const std::size_t from = at + 20;
            if (way == 0) for (uint32_t c = first; c <= last; ++c) numbers[c] = c - first + big(from, 2);
            if (way == 1) for (uint32_t c = first; c <= last; ++c) if (const uint32_t n = big(from + (c - first) * 2, 2); n != 0xFFFF) numbers[c] = n;
            if (way == 2) for (uint32_t i = 0; i < big(from, 2); ++i) numbers[big(from + 2 + i * 4, 2)] = big(from + 4 + i * 4, 2);
        }
        at += size;
    }
    if (format != 3 || cellWidth == 0 || cellHeight == 0 || across == 0 || down == 0 || sheets == 0 || sheets > 32 || sheetWidth > 1024 || sheetHeight > 1024 ||
        sheetSize < sheetWidth * sheetHeight * 2 || image + std::size_t{sheetSize} * sheets > data.size() || widths.empty() || widths.size() > 1024)
        return font;

    // All letters side by side in one texture, with room between them.
    constexpr uint32_t kRowOf = 16;
    const uint32_t stepX = cellWidth + 2, stepY = cellHeight + 2, rows = static_cast<uint32_t>(widths.size() + kRowOf - 1) / kRowOf;
    const uint32_t width = stepX * kRowOf, height = stepY * rows;
    std::vector<uint8_t> pixels(std::size_t{width} * height * 4);
    for (uint32_t n = 0; n < widths.size() && n < across * down * sheets; ++n) {
        const uint32_t sheet = n / (across * down), place = n % (across * down);
        const uint32_t fromX = place % across * (cellWidth + 1) + 1, fromY = place / across * (cellHeight + 1) + 1;
        for (uint32_t y = 0; y < cellHeight; ++y)
            for (uint32_t x = 0; x < cellWidth; ++x) {
                const uint32_t sx = fromX + x, sy = fromY + y;
                if (sx >= sheetWidth || sy >= sheetHeight) continue;
                const std::size_t from = image + std::size_t{sheet} * sheetSize + ((sy / 4 * (sheetWidth / 4) + sx / 4) * 16 + sy % 4 * 4 + sx % 4) * 2;
                const std::size_t to = ((n / kRowOf * stepY + 1 + y) * std::size_t{width} + n % kRowOf * stepX + 1 + x) * 4;
                pixels[to] = pixels[to + 1] = pixels[to + 2] = data[from + 1];
                pixels[to + 3] = data[from];
            }
    }
    font.texture = aurora_imgui_add_texture(width, height, pixels.data());
    if (font.texture == 0) return font;
    const float tall = static_cast<float>(cellHeight);
    for (const auto& [letter, n] : numbers) {
        if (n >= widths.size()) continue;
        const auto [left, wide, advance] = widths[n];
        const float x = static_cast<float>(n % kRowOf * stepX + 1), y = static_cast<float>(n / kRowOf * stepY + 1), w = static_cast<float>(std::min<int>(wide, static_cast<int>(cellWidth)));
        font.glyphs[letter] = {x / static_cast<float>(width), y / static_cast<float>(height), (x + w) / static_cast<float>(width), (y + tall) / static_cast<float>(height),
                               static_cast<float>(left) / tall, w / tall, static_cast<float>(std::max(advance, 1)) / tall};
    }
    return font;
}
const GameFont& Font() {
    static const GameFont font = [] {
        GameFont read = Read();
        RT_LOG(RT_TAG_RUNTIME) << "Match lines: " << read.glyphs.size() << " letters from the game's font" << std::endl;
        return read;
    }();
    return font;
}

// Anything broken becomes "?", and so do line breaks and other control characters a space.
std::vector<uint32_t> Letters(const std::string& text) {
    std::vector<uint32_t> all;
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<uint8_t>(text[i++]);
        const int more = first < 0x80 ? 0 : (first & 0xE0) == 0xC0 ? 1 : (first & 0xF0) == 0xE0 ? 2 : (first & 0xF8) == 0xF0 ? 3 : -1;
        uint32_t letter = more < 0 ? '?' : more == 0 ? first : first & (0x3Fu >> more);
        for (int j = 0; j < more; ++j) {
            if (i >= text.size() || (static_cast<uint8_t>(text[i]) & 0xC0) != 0x80) {
                letter = '?';
                break;
            }
            letter = letter << 6 | (static_cast<uint8_t>(text[i++]) & 0x3Fu);
        }
        all.push_back(letter < 0x20 || (letter >= 0x7F && letter < 0xA0) ? ' ' : letter);
    }
    return all;
}

// Where a letter's picture comes from: the game's font, or else the menus', or else a "?".
struct Found {
    const Glyph* game = nullptr;
    const ImFontGlyph* menu = nullptr;
};
Found Find(uint32_t letter) {
    const auto& glyphs = Font().glyphs;
    if (const auto at = glyphs.find(letter); at != glyphs.end()) return {&at->second};
    ImFont* const font = ImGui::GetFont();
    if (letter <= IM_UNICODE_CODEPOINT_MAX)
        if (const ImFontGlyph* glyph = font->FindGlyphNoFallback(static_cast<ImWchar>(letter))) return {nullptr, glyph};
    if (const auto at = glyphs.find('?'); at != glyphs.end()) return {&at->second};
    return {nullptr, font->FindGlyph('?')};
}
constexpr float kMenuPart = 0.85f;    // the menus' font looks bigger
float Advance(uint32_t letter) {
    const Found found = Find(letter);
    return found.game != nullptr ? found.game->advance * kTextSize : found.menu != nullptr ? found.menu->AdvanceX / ImGui::GetFont()->FontSize * kTextSize * kMenuPart : 0;
}

struct Row {
    std::vector<uint32_t> letters;
    float width = 0;
};
void Cut(Row& row, float widest) {    // with "..." at the end
    const float dots = 3 * Advance('.');
    while (!row.letters.empty() && row.width + dots > widest) {
        row.width -= Advance(row.letters.back());
        row.letters.pop_back();
    }
    row.letters.insert(row.letters.end(), 3, '.');
    row.width += dots;
}
Row OneRow(const std::string& text, float widest) {
    Row row{Letters(text)};
    for (const uint32_t letter : row.letters) row.width += Advance(letter);
    if (row.width > widest) Cut(row, widest);
    return row;
}
std::vector<Row> Wrap(const std::string& text, float widest, int most) {
    std::vector<Row> rows(1);
    std::size_t space = 0;    // where the row could end, 0 for nowhere
    for (const uint32_t letter : Letters(text)) {
        Row* row = &rows.back();
        const float advance = Advance(letter);
        if (row->width + advance > widest && !row->letters.empty() && letter != ' ') {
            if (rows.size() == static_cast<std::size_t>(std::max(most, 1))) {
                Cut(*row, widest);
                return rows;
            }
            Row next;
            if (space != 0) {
                next.letters.assign(row->letters.begin() + static_cast<std::ptrdiff_t>(space), row->letters.end());
                row->letters.resize(space);
                for (const uint32_t moved : next.letters) next.width += Advance(moved);
                row->width -= next.width;
            }
            rows.push_back(std::move(next));
            row = &rows.back();
            space = 0;
        }
        row->letters.push_back(letter);
        row->width += advance;
        if (letter == ' ') space = row->letters.size();
    }
    for (Row& row : rows)
        while (!row.letters.empty() && row.letters.back() == ' ') {
            row.width -= Advance(' ');
            row.letters.pop_back();
        }
    return rows;
}

ImU32 Faded(ImU32 color, float alpha) {
    return (color & 0x00FFFFFFu) | static_cast<ImU32>(static_cast<float>(color >> 24) * std::clamp(alpha, 0.0f, 1.0f)) << 24;
}
// Where the picture is in the window, and how many pixels one of its 480 lines has.
struct Picture {
    float x = 0, y = 0, width = 0, unit = 0;
    ImVec2 at(float px, float py) const { return {x + px * unit, y + py * unit}; }
};
bool Look(Picture& picture) {
    float left = 0, top = 0, width = 0, height = 0;
    if (ImGui::GetCurrentContext() == nullptr || !aurora::window::get_picture_area(left, top, width, height)) return false;
    const ImGuiViewport& window = *ImGui::GetMainViewport();
    picture = {window.Pos.x + left * window.Size.x, window.Pos.y + top * window.Size.y, 0, height * window.Size.y / 480};
    if (!(picture.unit > 0)) return false;
    picture.width = width * window.Size.x / picture.unit;
    return true;
}
void Write(ImDrawList& list, const Picture& picture, const Row& row, float x, float y, ImU32 color, float alpha, float size = kTextSize) {
    const auto once = [&](float shift, ImU32 ink) {
        float at = x;
        for (const uint32_t letter : row.letters) {
            const Found found = Find(letter);
            if (const Glyph* glyph = found.game) {
                const float left = at + std::max(glyph->left, 0.0f) * size;
                if (glyph->width > 0)
                    list.AddImage(Font().texture, picture.at(left + shift, y + shift), picture.at(left + glyph->width * size + shift, y + size + shift),
                                  {glyph->u0, glyph->v0}, {glyph->u1, glyph->v1}, ink);
            } else if (found.menu != nullptr && found.menu->Visible) {
                const float part = kTextSize * kMenuPart / ImGui::GetFont()->FontSize;
                const ImFontGlyph& g = *found.menu;
                list.AddImage(ImGui::GetFont()->ContainerAtlas->TexID, picture.at(at + g.X0 * part + shift, y + 1 + g.Y0 * part + shift),
                              picture.at(at + g.X1 * part + shift, y + 1 + g.Y1 * part + shift), {g.U0, g.V0}, {g.U1, g.V1}, ink);
            }
            at += Advance(letter) / kTextSize * size;
        }
    };
    once(1, Faded(IM_COL32(0, 0, 0, 190), alpha));
    once(0, Faded(color, alpha));
}
void Plate(ImDrawList& list, const Picture& picture, float x, float y, float width, float height, uint32_t color, float alpha) {
    const float round = kRound * picture.unit;
    list.AddRectFilled(picture.at(x + 1.7f, y + 2.4f), picture.at(x + width + 1.7f, y + height + 2.4f), Faded(IM_COL32(0, 0, 0, 110), alpha), round);
    list.AddRectFilled(picture.at(x, y), picture.at(x + width, y + height), Faded(kBody, alpha), round);
    list.AddRect(picture.at(x, y), picture.at(x + width, y + height), Faded(color, alpha), round, 0, kEdge * picture.unit);
}

// White with a dark edge, so that it can be seen on any color. 1.5 times as high as wide.
void Phone(ImDrawList& list, const Picture& picture, float x, float y, float width) {
    const float one = width / 9, round = 1.8f * one * picture.unit;
    constexpr ImU32 kDark = IM_COL32(8, 8, 24, 255);
    list.AddRectFilled(picture.at(x - 1.1f, y - 1.1f), picture.at(x + width + 1.1f, y + 13.4f * one + 1.1f), kDark, round * 1.5f);
    list.AddRectFilled(picture.at(x, y), picture.at(x + width, y + 13.4f * one), IM_COL32_WHITE, round);
    list.AddRectFilled(picture.at(x + 1.3f * one, y + 1.7f * one), picture.at(x + 7.7f * one, y + 9.8f * one), kDark);
    list.AddCircleFilled(picture.at(x + 4.5f * one, y + 11.6f * one), 0.9f * one * picture.unit, kDark);
}

struct Laid {
    Row tag;
    std::vector<Row> rows;
    float tagWidth = 0, width = 0, height = 0;
};
Laid Lay(const Line& line, float widest, int most) {
    Laid laid;
    laid.tag = OneRow(line.tag, widest * 0.4f);
    laid.tagWidth = kTagLeft + laid.tag.width + kTagRight;
    const float around = laid.tagWidth + kTextLeft + kTextRight;
    laid.rows = Wrap(line.text, std::max(widest - around, 30.0f), most);
    float text = 0;
    for (const Row& row : laid.rows) text = std::max(text, row.width);
    laid.width = around + text;
    laid.height = kPlate + kRow * static_cast<float>(laid.rows.size() - 1);
    return laid;
}
} // namespace lines

uint32_t SeatColor(int seat) {
    constexpr uint32_t kColors = 0x80417720u + 72;    // the game's own table, red first
    const uint32_t settings = seat < 0 || seat > 3 || !OnlineMatch::InMatch() ? 0 : Memory::Read32(0x8081727Cu);
    if (settings == 0) return kNeutral;
    const uint32_t info = settings + 0x218u + static_cast<uint32_t>(seat) * 0x84u;
    const uint32_t color = Memory::Read32(kColors + std::min(Memory::Read32(info + 0x6C), 15u) * 4);
    return Color(static_cast<uint8_t>(color >> 24), static_cast<uint8_t>(color >> 16), static_cast<uint8_t>(color >> 8));
}

bool Shown(float& width) {
    lines::Picture picture;
    if (!lines::Look(picture)) return false;
    width = picture.width;
    return true;
}

float Covered(float menuBar) {
    lines::Picture picture;
    return lines::Look(picture) ? std::max(ImGui::GetMainViewport()->Pos.y + menuBar - picture.y, 0.0f) / picture.unit : 0;
}

float Height(const Line& line, float widest, int rows) { return lines::Lay(line, widest, rows).height; }

float Draw(ImDrawList& list, const Line& line, float x, float y, float place, float widest, float alpha, int rows) {
    using namespace lines;
    Picture picture;
    if (!Look(picture)) return 0;
    const Laid laid = Lay(line, widest, rows);
    x -= laid.width * place;
    Plate(list, picture, x, y, laid.width, laid.height, line.color, alpha);
    list.AddQuadFilled(picture.at(x, y), picture.at(x + laid.tagWidth + kSlant, y), picture.at(x + laid.tagWidth, y + laid.height), picture.at(x, y + laid.height), Faded(line.color, alpha));
    // White can't be read on a bright color.
    const uint32_t c = line.color;
    const bool bright = (c & 0xFF) * 3 + (c >> 8 & 0xFF) * 6 + (c >> 16 & 0xFF) > 1900;
    Write(list, picture, laid.tag, x + kTagLeft, y + kAbove, bright ? IM_COL32(20, 20, 50, 255) : IM_COL32_WHITE, alpha);
    float at = y + kAbove;
    for (const Row& row : laid.rows) {
        Write(list, picture, row, x + laid.tagWidth + kTextLeft, at, IM_COL32_WHITE, alpha);
        at += kRow;
    }
    return laid.height;
}

void DrawEye(ImDrawList& list, int count, float right, float y) {
    using namespace lines;
    Picture picture;
    if (!Look(picture)) return;
    const Row number = OneRow(std::to_string(count), 40);
    const float width = 6 + 20 + 5 + number.width + 7, x = right - width;
    Plate(list, picture, x, y, width, kPlate, kNeutral, 1);
    const float middle = x + 16, half = y + kPlate / 2;
    for (int i = 0; i <= 12; ++i) {
        const float along = 3.14159265f * static_cast<float>(i) / 12, dx = 9.5f * std::cos(along), dy = 6 * std::sin(along);
        list.PathLineTo(picture.at(middle + dx, half - dy));
    }
    for (int i = 11; i > 0; --i) {
        const float along = 3.14159265f * static_cast<float>(i) / 12;
        list.PathLineTo(picture.at(middle + 9.5f * std::cos(along), half + 6 * std::sin(along)));
    }
    list.PathFillConvex(IM_COL32_WHITE);
    list.AddCircleFilled(picture.at(middle, half), 3.6f * picture.unit, kBody);
    list.AddCircleFilled(picture.at(middle + 1.2f, half - 1.2f), 1.1f * picture.unit, IM_COL32_WHITE);
    Write(list, picture, number, x + 31, y + kAbove, IM_COL32_WHITE, 1);
}

void DrawPhone(ImDrawList& list, float x, float y, float width) {
    lines::Picture picture;
    if (lines::Look(picture)) lines::Phone(list, picture, x, y, width);
}
float Width(const std::string& text, float height) { return lines::OneRow(text, 10000).width / lines::kTextSize * height; }
float DrawPhones(ImDrawList& list, int count, const std::string& key, const std::string& text, float right, float y) {
    using namespace lines;
    Picture picture;
    if (!Look(picture)) return 0;
    const Row number = OneRow(std::to_string(count), 40), cap = OneRow(key, 60), what = OneRow(text, 120);
    const float capWide = cap.letters.empty() ? 0 : std::max(cap.width + 6, 16.0f), afterNumber = count < 0 ? 5 : 9 + 9 + 5 + number.width + 9;
    const float width = afterNumber + (capWide > 0 ? capWide + 4 : 0) + what.width + 10, x = right - width, round = kSignHigh / 2 * picture.unit;
    list.AddRectFilled(picture.at(x, y), picture.at(x + width, y + kSignHigh), IM_COL32(8, 8, 12, 215), round);
    list.AddRect(picture.at(x, y), picture.at(x + width, y + kSignHigh), IM_COL32(205, 205, 205, 255), round, 0, 1.1f * picture.unit);
    if (count >= 0) Phone(list, picture, x + 9, y + 2.8f, 9);
    const float line = y + 1.2f;
    if (count >= 0) Write(list, picture, number, x + 23, line, IM_COL32_WHITE, 1);
    float at = x + afterNumber;
    if (capWide > 0) {    // like the keys in the game's own hints
        list.AddRectFilled(picture.at(at, y + 1.9f), picture.at(at + capWide, y + 17.2f), IM_COL32(150, 152, 160, 255), 3 * picture.unit);
        list.AddRectFilled(picture.at(at + 0.8f, y + 2.3f), picture.at(at + capWide - 0.8f, y + 15.6f), IM_COL32(245, 245, 247, 255), 2.4f * picture.unit);
        float letterAt = at + (capWide - cap.width) / 2;
        for (const uint32_t letter : cap.letters) {    // without the shadow, which would blur dark letters
            if (const Glyph* glyph = Find(letter).game; glyph != nullptr && glyph->width > 0) {
                const float left = letterAt + std::max(glyph->left, 0.0f) * kTextSize;
                list.AddImage(Font().texture, picture.at(left, y + 0.9f), picture.at(left + glyph->width * kTextSize, y + 0.9f + kTextSize), {glyph->u0, glyph->v0}, {glyph->u1, glyph->v1},
                              IM_COL32(24, 24, 44, 255));
            }
            letterAt += Advance(letter);
        }
        at += capWide + 4;
    }
    Write(list, picture, what, at, line, IM_COL32_WHITE, 1);
    return width;
}

void DrawPanel(ImDrawList& list, float x, float y, float width, float height, uint32_t color) {
    lines::Picture picture;
    if (lines::Look(picture)) list.AddRectFilled(picture.at(x, y), picture.at(x + width, y + height), color, 8 * picture.unit);
}
float DrawText(ImDrawList& list, const std::string& text, float x, float y, float widest, float size, int rows) {
    using namespace lines;
    Picture picture;
    if (!Look(picture)) return 0;
    std::vector<Row> all;
    if (rows > 1) {
        all = Wrap(text, widest / size * kTextSize, rows);
    } else {
        all.push_back(OneRow(text, 10000));
        size = std::min(size, kTextSize * widest / std::max(all[0].width, 1.0f));
    }
    const float high = size * kRow / kTextSize;
    for (std::size_t i = 0; i < all.size(); ++i)
        Write(list, picture, all[i], x - all[i].width / kTextSize * size / 2, y + high * static_cast<float>(i), IM_COL32_WHITE, 1, size);
    return high * static_cast<float>(all.size());
}

} // namespace FsMatchLines
