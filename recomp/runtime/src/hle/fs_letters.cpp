#include "fs_letters.h"

#include <algorithm>
#include <string_view>

#include "fs_game_menu_parts.h"

namespace LettersOnScreen {
using FsPanelArt::Box;
constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
constexpr int kColumns = 9, kRows = 4, kSpace = 36, kDelete = 37, kDone = 38, kKeys = 39;
constexpr float kGap = 3.5f;

Box Place(const Box& box, int key) {
    const float high = (FsLetters::kHeight - kGap * kRows) / (kRows + 1);
    const int row = key < kSpace ? key / kColumns : kRows, column = key < kSpace ? key % kColumns : key - kSpace, columns = key < kSpace ? kColumns : 3;
    const float wide = (box.width() - kGap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const float left = box.left + (wide + kGap) * static_cast<float>(column), top = box.top + (high + kGap) * static_cast<float>(row);
    return {left, top, left + wide, top + high};
}

std::string Label(int key) {
    using FsGameMenu::Words;
    if (key == kSpace) return Words("Space", "Espace", "Espacio");
    if (key == kDelete) return Words("Delete", "Effacer", "Borrar");
    if (key == kDone) return Words("Done", "Terminé", "Listo");
    return std::string(1, kLetters[static_cast<size_t>(key)]);
}
} // namespace LettersOnScreen

std::string FsLetters::choose(int key) {
    using namespace LettersOnScreen;
    at_ = key;
    if (key == kDone) hide();
    if (key == kDone) return {};
    return key == kSpace ? " " : key == kDelete ? "\b" : std::string(1, kLetters[static_cast<size_t>(key)]);
}

std::string FsLetters::press(uint32_t pressed) {
    using namespace LettersOnScreen;
    using namespace FsGameMenu::parts;
    if ((pressed & kCancel) != 0) {
        hide();
        return {};
    }
    const bool wide = at_ >= kSpace;
    if ((pressed & kLeft) != 0) at_ = wide ? kSpace + (at_ - kSpace + 2) % 3 : at_ / kColumns * kColumns + (at_ % kColumns + kColumns - 1) % kColumns;
    if ((pressed & kRight) != 0) at_ = wide ? kSpace + (at_ - kSpace + 1) % 3 : at_ / kColumns * kColumns + (at_ % kColumns + 1) % kColumns;
    // The three wide ones are below three letters each.
    if ((pressed & kUp) != 0) at_ = wide ? (kRows - 1) * kColumns + (at_ - kSpace) * 3 + 1 : at_ < kColumns ? kSpace + at_ / 3 : at_ - kColumns;
    if ((pressed & kDown) != 0) at_ = wide ? (at_ - kSpace) * 3 + 1 : at_ >= kSpace - kColumns ? kSpace + at_ % kColumns / 3 : at_ + kColumns;
    return (pressed & kOk) != 0 ? choose(at_) : std::string{};
}

std::string FsLetters::click(const FsPanelArt::Box& box, float x, float y) {
    using namespace LettersOnScreen;
    for (int key = 0; key < kKeys; ++key)
        if (Place(box, key).has(x, y)) return choose(key);
    return {};
}

void FsLetters::draw(ImDrawList& list, const FsPanelArt::Area& p, const FsPanelArt::Box& box) const {
    using namespace LettersOnScreen;
    const float u = p.unit;
    for (int key = 0; key < kKeys; ++key) {
        const Box at = Place(box, key);
        const bool selected = key == at_;
        list.AddRectFilled(p.at(at.left, at.top), p.at(at.right, at.bottom), selected ? IM_COL32(236, 126, 58, 255) : IM_COL32(72, 94, 146, 255), 4 * u);
        list.AddRect(p.at(at.left, at.top), p.at(at.right, at.bottom), selected ? IM_COL32(255, 238, 194, 255) : IM_COL32(157, 180, 220, 255), 4 * u, 0, (selected ? 2.0f : 1.0f) * u);
        FsPictureText::Write(list, p.at((at.left + at.right) / 2, (at.top + at.bottom) / 2 - 8.4f), 13.5f * u, FsPanelArt::kWhite, Label(key), (at.width() - 6) * u, FsPictureText::Side::Middle, 0.2f * u);
    }
}
