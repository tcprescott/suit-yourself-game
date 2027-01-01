#include "board_editor.h"

#include "aurora_events.h"
#include "custom_boards.h"
#include "fs_test_play.h"
#include "tool_window.h"

#include <boardeditor/editor.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace BoardEditor {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

using Clock = std::chrono::steady_clock;

std::shared_ptr<ToolWindow> g_window;
std::unique_ptr<boardeditor::Editor> g_editor;
bool g_exitAfterwards = false; // the player closed the game, and is being asked about unsaved changes
bool g_unsaved = false;
float g_fontScale = 0.0f;      // what the fonts were made for
float g_newScale = 0.0f;       // what the window needs now
Clock::time_point g_newScaleSince;
Clock::time_point g_lastDraw;

std::string ToUtf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

// One folder per board, with the board's .yaml file in it.
std::vector<boardeditor::BoardEntry> Boards() {
    std::vector<boardeditor::BoardEntry> found;
    std::error_code error;
    std::filesystem::directory_iterator folders(CustomBoards::Folder(), error);
    for (; !error && folders != std::filesystem::directory_iterator(); folders.increment(error)) {
        std::error_code ignored;
        if (!folders->is_directory(ignored)) continue;
        std::filesystem::directory_iterator files(folders->path(), ignored);
        for (; !ignored && files != std::filesystem::directory_iterator(); files.increment(ignored)) {
            const std::string extension = ToUtf8(files->path().extension());
            if (extension != ".yaml" && extension != ".yml") continue;
            found.push_back({ToUtf8(files->path().stem()), ToUtf8(files->path())});
        }
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return found;
}

void MakeFonts(float scale) {
    // Without this, every change of the window's size would leave three more fonts behind.
    if (g_fontScale > 0.0f) ImGui::GetIO().Fonts->Clear();
    g_editor->loadFonts(scale);
    g_fontScale = g_newScale = scale;
}

void Prepare(ToolWindow& window) {
    // 1 for a window with 1920x1080 pixels.
    const float scale = std::min(window.width() / 1920.0f, window.height() / 1080.0f) * window.pixels();
    if (!(scale > 0.0f)) return;
    if (g_fontScale == 0.0f) {
        MakeFonts(scale);
    } else if (std::fabs(scale - g_newScale) > 0.001f) {
        // While the window is being resized the old fonts are stretched; new ones wait until it rests.
        g_newScale = scale;
        g_newScaleSince = Clock::now();
    } else if (g_newScale != g_fontScale && Clock::now() - g_newScaleSince > std::chrono::milliseconds(300)) {
        MakeFonts(scale);
    }
}

void Draw(ToolWindow& window) {
    g_lastDraw = Clock::now();
    const bool open = g_editor->draw(); // when it throws, the board stays open, so nothing is lost by trying again
    if (!g_editor->leaving()) g_exitAfterwards = false; // they chose to stay
    const bool unsaved = g_editor->document().unsaved();
    if (g_unsaved && !unsaved) CustomBoards::Rescan();
    g_unsaved = unsaved;
    if (open) return;
    window.close();
    g_window.reset();
    g_editor.reset();
    if (g_exitAfterwards) ExitForAuroraWindowClose();
}

} // namespace detail

void Open() {
    using namespace detail;
    if (g_window) return g_window->raise();
    boardeditor::Host host;
    host.folder = ToUtf8(CustomBoards::Folder());
    host.boards = Boards;
    host.play = [](const std::string& path) {
        const std::string problem = FsTestPlay::Start(path);
        if (problem.empty()) ToolWindow::ShowGame();
        return problem;
    };
    host.limits = CustomBoards::GameLimits();
    g_fontScale = 0.0f;
    g_unsaved = false;
    g_exitAfterwards = false;
    g_lastDraw = Clock::now();
    g_editor = std::make_unique<boardeditor::Editor>(std::move(host));
    ToolWindow::Options options;
    options.title = "Board editor - Suit Yourself";
    options.width = 1280;
    options.height = 720;
    options.minWidth = 800;
    options.minHeight = 450;
    ToolWindow::Callbacks callbacks;
    callbacks.prepare = Prepare;
    callbacks.draw = Draw;
    callbacks.closing = [](ToolWindow&) {
        if (g_editor && !g_editor->leaving()) g_editor->leave();
    };
    g_window = ToolWindow::Open(options, std::move(callbacks));
    if (!g_window) g_editor.reset();
}

bool HoldExit() {
    using namespace detail;
    // If nothing is being drawn, the player can't see the question, so let them out. A window that was minimized
    // comes back first.
    if (!g_editor || !g_editor->document().unsaved()) return false;
    if (g_exitAfterwards && Clock::now() - g_lastDraw > std::chrono::seconds(2)) return false;
    if (!g_editor->leaving()) g_editor->leave();
    g_exitAfterwards = true;
    g_lastDraw = Clock::now();
    g_window->raise();
    return true;
}

} // namespace BoardEditor
