// The board editor's screen, drawn with Dear ImGui.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "boardeditor/document.h"

struct ImFont;

namespace boardeditor {

struct BoardEntry {
    std::string name;
    std::string path; // its .yaml file
};

// What the editor needs from the program it runs in. Paths are UTF-8.
struct Host {
    std::string folder; // where new boards are saved, each in a folder of its own
    std::function<std::vector<BoardEntry>()> boards; // to choose from in "Open"
    // Starts a match on a saved board, beside the editor, which stays open.
    // Returns an empty string on success, otherwise the error. Leave it empty
    // if the program can't.
    std::function<std::string(const std::string& path)> play;
    boardfile::Limits limits;
};

class Editor {
public:
    explicit Editor(Host host);
    ~Editor();

    // Adds the editor's font to ImGui. Call it between frames, on the thread
    // that draws, and again after a change of `scale` (1 for a window with
    // 1920x1080 pixels). Text only looks blurry until it matches.
    void loadFonts(float scale);

    // Draws one frame over the whole ImGui viewport. Returns false once the
    // player has left the editor.
    bool draw();

    // Asks to leave, as the "Exit" button does: at once, or after a question
    // when there are unsaved changes. leaving() is false again if the player
    // chose to stay.
    void leave();
    bool leaving() const;

    Document& document();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace boardeditor
