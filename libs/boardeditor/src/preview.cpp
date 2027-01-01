#include "boardeditor/preview.h"

#include <algorithm>
#include <cmath>

#include "art.h"
#include "boardeditor/document.h"

namespace boardeditor {

void drawPreview(ImDrawList* dl, ImVec2 a, ImVec2 b, const boardfile::Board& board) {
    constexpr float kTile = 64;
    dl->AddRectFilledMultiColor(a, b, IM_COL32(34, 92, 150, 255), IM_COL32(34, 92, 150, 255), IM_COL32(20, 122, 128, 255),
                                IM_COL32(20, 122, 128, 255));
    if (board.squares.empty()) return;
    ImVec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f};
    for (const auto& s : board.squares) {
        low = {std::min(low.x, static_cast<float>(s.x)), std::min(low.y, static_cast<float>(s.y))};
        high = {std::max(high.x, s.x + kTile), std::max(high.y, s.y + kTile)};
    }
    const float zoom = std::min({(b.x - a.x) * 0.92f / (high.x - low.x), (b.y - a.y) * 0.92f / (high.y - low.y), 1.0f});
    const ImVec2 origin{(a.x + b.x - (low.x + high.x) * zoom) / 2, (a.y + b.y - (low.y + high.y) * zoom) / 2};
    const auto corner = [&](const boardfile::Square& s) { return ImVec2{origin.x + s.x * zoom, origin.y + s.y * zoom}; };
    const int count = static_cast<int>(board.squares.size());
    const float half = kTile * zoom / 2;
    dl->PushClipRect(a, b, true);
    for (int i = 0; i < count; ++i)
        for (int k = i + 1; k < count; ++k) {
            if (!isLinked(board, i, k) && !isLinked(board, k, i)) continue;
            const ImVec2 p = corner(board.squares[i]), q = corner(board.squares[k]);
            dl->AddLine({p.x + half, p.y + half}, {q.x + half, q.y + half}, IM_COL32(255, 255, 255, 200), std::max(1.5f, 10 * zoom));
        }
    art::Fonts fonts;
    fonts.small = fonts.normal = fonts.large = ImGui::GetFont();
    for (const auto& s : board.squares) art::square(dl, fonts, corner(s), kTile * zoom, s);
    dl->PopClipRect();
}

} // namespace boardeditor
