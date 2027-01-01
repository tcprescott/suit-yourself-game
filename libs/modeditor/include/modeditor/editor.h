// The mod editor's screen, drawn with Dear ImGui.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace modeditor {

// Something the game asks mods, for the list beside the text.
struct Event {
    std::string name;
    std::string arguments; // as in "player, amount". Returning the last one changes nothing
    std::string about;     // when it is asked, and what may be answered
};

struct ModEntry {
    std::string name;
    std::string path;    // of its script
    enum class State { NotLoaded, Running, SwitchedOff } state = State::NotLoaded;
    std::string problem; // why the version in the file doesn't run. An older one can be running all the same
};

// Something about one line of a script.
struct Finding {
    int line = 0;       // from 1, or 0 if it is about the whole mod
    bool error = false; // the mod wouldn't work. Otherwise a hint
    std::string words;
};

// A check of a text that has begun. It goes on for a few milliseconds each time it is called, and returns true once it is
// done and `out` has everything it found. Until then, `out` has what it found so far.
using Checking = std::function<bool(std::vector<Finding>& out)>;

// What the editor needs from the program it runs in. Paths are UTF-8.
struct Host {
    std::string folder;                      // where new mods are saved
    std::vector<Event> events;
    std::function<std::vector<ModEntry>()> mods;
    std::vector<std::string> playerFields, squareFields, matchFields; // what scripts can read, as in player.cash
    std::function<Checking(const std::string& name, const std::string& source)> check;
    std::function<void()> saved;             // files changed, so the game should look
    std::function<void()> openFolder;
};

class Editor {
public:
    explicit Editor(Host host);
    ~Editor();

    // Adds the font for the text to the current ImGui context, for letters of `size` pixels that are drawn as
    // `size` / `density` of ImGui's units. Call it between frames; it does nothing if that font is there already.
    static void loadFont(float size, float density);

    // Draws one frame within the ImGui window that is open. Returns false once the player has left.
    bool draw();

    // Asks to leave: at once, or after a question when there are unsaved changes. leaving() is false again if the
    // player chose to stay.
    void leave();
    bool leaving() const;
    bool unsaved() const;
    // What is shown about the mod in front.
    std::vector<Finding> findings() const;

    void open(const std::string& name);
    // Something a mod printed.
    void print(const std::string& name, const std::string& line);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace modeditor
