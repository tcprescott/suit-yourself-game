// Gives the windows of the menu (FsMenu::OpenWindow) windows of their own beside the game's.
#include "fs_input.h"
#include "fs_menu.h"
#include "tool_window.h"

#include <SDL3/SDL_events.h>
#include <imgui.h>

#include <map>
#include <memory>
#include <string>
#include <utility>

namespace FsMenu {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace window_detail {

struct Page {
    std::weak_ptr<ToolWindow> window;
    std::function<void()> draw;
    bool filled = false; // the page fills the window, whose size is the player's
};
std::map<std::string, Page> g_pages; // by title

void DrawFrame(ToolWindow& window, const std::string& title) {
    const auto found = g_pages.find(title);
    if (found == g_pages.end()) return window.close();
    const auto draw = found->second.draw; // it may open another page in this window
    const float scale = window.scale();
    ImGui::GetIO().FontGlobalScale = scale;
    PushStyle(scale);
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool shown = ImGui::Begin("window", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    if (shown) {
        const ImVec2 margin = ImGui::GetStyle().WindowPadding;
        if (found->second.filled) {
            DrawFilledPage(draw, window.width() - margin.x * 2.0f, window.height() - margin.y * 2.0f);
        } else {
            const PageSize size = DrawPage(draw, window.maxWidth() - margin.x * 2.0f, window.maxHeight() - margin.y * 2.0f);
            window.fit(size.width, size.height);
        }
    }
    ImGui::End();
    PopStyle();
    if (TakeCloseRequest()) window.close();
}

bool Make(const std::string& title, const std::function<void()>& draw, const WindowSize& size) {
    if (const auto found = g_pages.find(title); found != g_pages.end()) {
        const auto window = found->second.window.lock();
        if (window && window->open()) {
            found->second.draw = draw;
            window->raise();
            return true;
        }
    }
    ToolWindow::Options options;
    options.title = title;
    options.fitted = size.width <= 0;
    if (!options.fitted) {
        options.width = size.width;
        options.height = size.height;
        options.minWidth = size.minWidth;
        options.minHeight = size.minHeight;
    }
    ToolWindow::Callbacks callbacks;
    callbacks.prepare = [](ToolWindow& window) { BetweenFrames(window.scale(), window.pixels()); };
    callbacks.draw = [title](ToolWindow& window) { DrawFrame(window, title); };
    callbacks.event = [](ToolWindow& window, const SDL_Event& event) {
        // A key that is being chosen in the settings.
        if (FsInput::HandleEvent(event, true, true)) return true;
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE && !event.key.repeat &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && !ImGui::GetIO().WantTextInput) {
            window.close();
            return true;
        }
        return false;
    };
    const auto window = ToolWindow::Open(options, std::move(callbacks));
    if (!window) return false;
    g_pages[title] = {window, draw, !options.fitted};
    return true;
}

} // namespace window_detail

void UseOwnWindows() { SetWindowMaker(window_detail::Make); }

} // namespace FsMenu
