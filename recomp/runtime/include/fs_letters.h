// Letters on screen, for typing with a controller: a grid that a panel of ours shows beside what is being typed.
// It keeps no text. What it gives back is like what FsInput::TakeText gives: letters in UTF-8, and "\b" for Delete.
#pragma once

#include <cstdint>
#include <string>

#include "fs_panel_art.h"

class FsLetters {
public:
    static constexpr float kHeight = 138;    // of the grid, in the units of fs_panel_art.h

    bool open() const { return open_; }
    void show() { open_ = true; at_ = 0; }
    void hide() { open_ = false; }

    // Buttons newly pressed, as in FsGameMenu::parts. B and "Done" close the grid.
    std::string press(uint32_t pressed);
    // A click at this place.
    std::string click(const FsPanelArt::Box& box, float x, float y);
    void draw(ImDrawList& list, const FsPanelArt::Area& p, const FsPanelArt::Box& box) const;

private:
    std::string choose(int key);
    bool open_ = false;
    int at_ = 0;    // 0 to 35 are the letters and digits, then space, Delete and Done
};
