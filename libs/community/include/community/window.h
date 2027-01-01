// The windows for community boards and texture packs, drawn with Dear ImGui. They fill the window that is open.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "community/boards.h"
#include "community/packs.h"

namespace community {

struct BoardsHost {
    std::function<void(const std::string& url)> openUrl;
    // Why the game can't play the board in this folder, or an empty text.
    std::function<std::string(const std::filesystem::path& folder)> problem;
    std::string mediaNote; // something to know about boards' music
    // Set when the game itself opened the window, perhaps with a controller: closes it. B does that then.
    std::function<void()> back;
};

class BoardsWindow {
public:
    explicit BoardsWindow(Boards& boards) : boards_(boards) {}
    void draw(const BoardsHost& host);

private:
    void drawList(const std::vector<Entry>& entries, const BoardsHost& host, float width, float height);
    void drawBoard(const Entry& entry, const BoardsHost& host);

    Boards& boards_;
    int lastFrame_ = -10;
    char search_[64] = {};
    int show_ = 0, sort_ = 0;
    std::string selected_;
    double selectedAt_ = 0;
    bool boardFocused_ = false;
    bool focusBoard_ = false; // the same for the board's buttons, once
    int focusList_ = 0; // for so many frames, puts the keyboard and the controller on the list
    bool media_ = true;
    int layout_ = 0;
    std::string confirm_; // the board that "Remove" was pressed for
    std::string error_;
};

struct PacksHost {
    std::function<void(const std::string& url)> openUrl;
    // Lets the player choose .zip files, and calls add() with them.
    std::function<void(const Pack& pack)> chooseFiles;
    // The pack in use, or an empty text for the game's own pictures.
    std::function<std::string()> current;
    std::function<void(const std::string& id)> use;
};

class PacksWindow {
public:
    explicit PacksWindow(Packs& packs) : packs_(packs) {}
    void draw(const PacksHost& host);

private:
    Packs& packs_;
    int lastFrame_ = -10;
    std::string confirm_, error_;
};

} // namespace community
