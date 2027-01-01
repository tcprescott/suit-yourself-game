// Windows of their own beside the game's, for what isn't the game: the board editor and the menu's windows.
//
// Each has its own ImGui context, fonts included, and is drawn by SDL's renderer, so nothing in it depends on the
// graphics device of the game. Everything here runs on the game's thread, which is the one that made the game's window.
#pragma once

#include <functional>
#include <memory>
#include <string>

struct SDL_Window;
union SDL_Event;

class ToolWindow {
public:
    struct Options {
        std::string title;
        // Sizes are for 96 dots per inch, and grow with the screen's scale.
        int width = 640, height = 400;
        int minWidth = 160, minHeight = 80;
        // The window gets the size that fit() gives, and the player can't change it.
        bool fitted = false;
    };
    struct Callbacks {
        // Before each ImGui frame: the place to change fonts, which can't be done within one.
        std::function<void(ToolWindow&)> prepare;
        // Draws one frame with ImGui.
        std::function<void(ToolWindow&)> draw;
        // An event for this window, with its ImGui context current. Returns true to keep it from ImGui.
        std::function<bool(ToolWindow&, const SDL_Event&)> event;
        // The player wants to close the window. Without this it closes; with it, call close() when ready.
        std::function<void(ToolWindow&)> closing;
    };

    // The window appears once it has something to show. Returns null if this system can't make one.
    static std::shared_ptr<ToolWindow> Open(const Options& options, Callbacks callbacks);

    // Hands an event to the window it belongs to. False if that is the game's, or none.
    static bool HandleEvent(const SDL_Event& event);
    // Draws every window that is due. Call it often, also while the game stands still.
    static void UpdateAll();
    static bool AnyOpen();
    // Whether the mouse is over one of these windows.
    static bool HasMouse();
    // Brings the game's window to the front.
    static void ShowGame();

    ~ToolWindow();
    ToolWindow(const ToolWindow&) = delete;
    ToolWindow& operator=(const ToolWindow&) = delete;

    // The window goes after the current frame. Its pointer stays valid as long as someone holds it.
    void close();
    bool open() const;
    // Brings it to the front.
    void raise();
    void setTitle(const std::string& title);
    // The size of what was drawn, in ImGui's units. For fitted windows, once per frame.
    void fit(float width, float height);

    // The size inside the window, in ImGui's units.
    float width() const;
    float height() const;
    // Pixels for each of ImGui's units: 2 on a Mac's Retina screen, 1 elsewhere.
    float pixels() const;
    // How much larger than at 96 dots per inch things should be, in ImGui's units.
    float scale() const;
    // The largest size that fits on the screen, in ImGui's units.
    float maxWidth() const;
    float maxHeight() const;

private:
    struct State;
    explicit ToolWindow(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};
