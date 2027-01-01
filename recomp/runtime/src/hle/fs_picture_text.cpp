#include "fs_picture_text.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <sstream>
#include <vector>

#include "fs_menu.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace FsPictureText {
namespace {
constexpr const char* kFontName = "Picture";
constexpr float kFontPixels = 44.0f, kLine = 1.25f;

ImFont* Font() {
    for (ImFont* font : ImGui::GetIO().Fonts->Fonts)
        if (std::strcmp(font->GetDebugName(), kFontName) == 0) return font->IsLoaded() ? font : nullptr;
    return nullptr;
}

// Where the character after the one at `at` begins.
size_t Next(const std::string& text, size_t at) {
    do ++at; while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);
    return at;
}

// Whole words, except those that are wider than a line.
std::vector<std::string> Lines(float size, const std::string& text, float most) {
    std::vector<std::string> lines(1);
    std::istringstream words(text);
    for (std::string word; words >> word;) {
        const std::string longer = lines.back().empty() ? word : lines.back() + ' ' + word;
        if (Width(size, longer) <= most) {
            lines.back() = longer;
            continue;
        }
        if (!lines.back().empty()) lines.emplace_back();
        for (size_t at = 0; at < word.size();) {
            const size_t next = Next(word, at);
            const std::string letter = word.substr(at, next - at);
            if (!lines.back().empty() && Width(size, lines.back() + letter) > most) lines.emplace_back();
            lines.back() += letter;
            at = next;
        }
    }
    return lines;
}
} // namespace

std::optional<Area> Picture() {
    float left = 0, top = 0, width = 0, height = 0;
    if (!aurora::window::get_picture_area(left, top, width, height)) return std::nullopt;
    const ImGuiViewport& window = *ImGui::GetMainViewport();
    const float unit = height * window.Size.y / 480.0f;
    if (!(unit > 0)) return std::nullopt;
    return Area{window.Pos.x + (left + width / 2) * window.Size.x, window.Pos.y + top * window.Size.y, unit, width * window.Size.x / 2 / unit};
}

void NeedFont() {
    if (ImGui::GetCurrentContext() == nullptr || ImGui::GetIO().Fonts->Locked) return;
    ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
    for (const ImFont* font : atlas.Fonts) if (std::strcmp(font->GetDebugName(), kFontName) == 0) return;    // others clear the atlas now and then
    if (atlas.Fonts.empty()) atlas.AddFontDefault();
    FsMenu::AddFont(atlas, kFontPixels, kFontName);
}

float Width(float size, const std::string& text) {
    ImFont* font = Font();
    return font == nullptr ? 0 : font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
}

float Write(ImDrawList& list, ImVec2 at, float size, ImU32 color, const std::string& text, float most, Side side, float thick) {
    ImFont* font = Font();
    if (font == nullptr) return 0;
    float width = Width(size, text);
    if (width > most) {
        at.y += size * (1 - most / width) / 2;
        size *= most / width;
        width = most;
    }
    if (side == Side::Middle) at.x = std::round(at.x - width / 2);    // or some lines look bolder than others
    if (side == Side::Right) at.x = std::round(at.x - width);
    for (float shift = -thick; shift <= thick; shift += std::max(thick / 2, 0.5f)) list.AddText(font, size, {at.x + shift, at.y}, color, text.c_str());
    return width;
}

void WriteLines(ImDrawList& list, ImVec2 middle, float size, ImU32 color, const std::string& text, float most, float thick) {
    const std::vector<std::string> lines = Lines(size, text, most);
    middle.y -= size * kLine * static_cast<float>(lines.size()) / 2;
    for (const std::string& line : lines) {
        Write(list, middle, size, color, line, most, Side::Middle, thick);
        middle.y += size * kLine;
    }
}

float WriteParagraph(ImDrawList& list, ImVec2 at, float size, ImU32 color, const std::string& text, float most, size_t lines, float thick) {
    if (Font() == nullptr || text.empty() || lines == 0) return 0;
    std::vector<std::string> all = Lines(size, text, most);
    if (all.size() > lines) {
        all.resize(lines);
        all.back() += "...";
    }
    for (size_t i = 0; i < all.size(); ++i) Write(list, {at.x, at.y + size * kLine * static_cast<float>(i)}, size, color, all[i], most, Side::Left, thick);
    return size * kLine * static_cast<float>(all.size());
}

} // namespace FsPictureText
