#include "tool_window.h"

#include "fs_window_icon.h"

#include <aurora/aurora.h>
#include <aurora/imgui_config.h>

#include <SDL3/SDL.h>
#include <backends/imgui_impl_sdl3.h>
#include <backends/imgui_impl_sdlrenderer3.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <exception>
#include <functional>
#include <iostream>
#include <utility>
#include <vector>

struct ToolWindow::State {
    Options options;
    Callbacks callbacks;
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* context = nullptr;
    std::array<SDL_Cursor*, ImGuiMouseCursor_COUNT> cursors{};
    int cursor = -2; // what the mouse looks like now; -2 when it isn't over this window
    int frames = 0;
    int fitWidth = 0, fitHeight = 0;
    float scale = 1.0f;  // of the screen, when its size was last chosen
    int settled = 0;     // frames in which the wanted size stayed the same
    bool shown = false;
    bool closed = false;
    bool overGame = false; // it is kept above the game, which fills the screen
    std::chrono::steady_clock::time_point last;
    std::chrono::steady_clock::time_point awake; // until when it is drawn all the time
};

// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace tool_window_detail {

using Clock = std::chrono::steady_clock;

std::vector<std::shared_ptr<ToolWindow>> g_windows;
bool g_updating = false;

// Makes ImGui use this window's context, on this thread only: the game's context stays current for the thread that
// renders the game, and for this one afterwards.
class Current {
public:
    explicit Current(ImGuiContext*& context) : before_(aurora_imgui::t_context) { aurora_imgui::t_context = &context; }
    ~Current() { aurora_imgui::t_context = before_; }
    Current(const Current&) = delete;
    Current& operator=(const Current&) = delete;

private:
    ImGuiContext** before_;
};

SDL_Rect Screen(SDL_Window* window) {
    SDL_Rect area{0, 0, 1280, 720};
    SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &area);
    return area;
}

// Windows and Linux count windows in pixels, so on a screen with another scale a window would look larger or smaller.
// It keeps its middle, and is moved wholly onto its screen: otherwise its larger part could end up on the screen that it
// came from, and it would go back and forth.
void KeepSize(SDL_Window* window, float ratio, SDL_Point least) {
    int x = 0, y = 0, w = 0, h = 0, title = 0;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowBordersSize(window, &title, nullptr, nullptr, nullptr); // some systems don't tell
    SDL_GetWindowSize(window, &w, &h);
    const SDL_Rect screen = Screen(window);
    const auto scaled = [ratio](int size) { return static_cast<int>(std::lround(static_cast<float>(size) * ratio)); };
    const int minWidth = std::min(scaled(least.x), screen.w * 9 / 10), minHeight = std::min(scaled(least.y), screen.h * 9 / 10);
    const int width = std::clamp(scaled(w), minWidth, std::max(minWidth, screen.w * 95 / 100));
    const int height = std::clamp(scaled(h), minHeight, std::max(minHeight, screen.h * 9 / 10));
    SDL_SetWindowMinimumSize(window, minWidth, minHeight);
    SDL_SetWindowSize(window, width, height);
    SDL_SetWindowPosition(window, std::max(std::min(x + (w - width) / 2, screen.x + screen.w - width), screen.x),
                          std::max(std::min(y + (h - height) / 2, screen.y + screen.h - height), screen.y + title));
}

SDL_SystemCursor CursorFor(ImGuiMouseCursor cursor) {
    switch (cursor) {
    case ImGuiMouseCursor_TextInput: return SDL_SYSTEM_CURSOR_TEXT;
    case ImGuiMouseCursor_ResizeAll: return SDL_SYSTEM_CURSOR_MOVE;
    case ImGuiMouseCursor_ResizeNS: return SDL_SYSTEM_CURSOR_NS_RESIZE;
    case ImGuiMouseCursor_ResizeEW: return SDL_SYSTEM_CURSOR_EW_RESIZE;
    case ImGuiMouseCursor_ResizeNESW: return SDL_SYSTEM_CURSOR_NESW_RESIZE;
    case ImGuiMouseCursor_ResizeNWSE: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case ImGuiMouseCursor_Hand: return SDL_SYSTEM_CURSOR_POINTER;
    case ImGuiMouseCursor_NotAllowed: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    default: return SDL_SYSTEM_CURSOR_DEFAULT;
    }
}

} // namespace tool_window_detail

ToolWindow::ToolWindow(std::unique_ptr<State> state) : state_(std::move(state)) {}

ToolWindow::~ToolWindow() {
    using namespace tool_window_detail;
    State& s = *state_;
    if (s.context != nullptr) {
        const Current current(s.context);
        if (ImGui::GetIO().BackendRendererUserData != nullptr) ImGui_ImplSDLRenderer3_Shutdown();
        if (ImGui::GetIO().BackendPlatformUserData != nullptr) ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }
    if (s.cursor != -2) SDL_SetCursor(SDL_GetDefaultCursor());
    for (SDL_Cursor* cursor : s.cursors) SDL_DestroyCursor(cursor);
    if (s.renderer != nullptr) SDL_DestroyRenderer(s.renderer);
    if (s.window != nullptr) SDL_DestroyWindow(s.window);
}

std::shared_ptr<ToolWindow> ToolWindow::Open(const Options& options, Callbacks callbacks) {
    using namespace tool_window_detail;
    SDL_Window* const game = aurora_get_window();
    if (game == nullptr) return nullptr;
    const SDL_DisplayID display = SDL_GetDisplayForWindow(game);
    // Windows and Linux count windows in pixels, so they grow with the screen's scale. macOS does that by itself.
    const float density = std::max(SDL_GetWindowPixelDensity(game), 1.0f);
    const float scale = std::max(SDL_GetWindowDisplayScale(game) / density, 1.0f);
    const SDL_Rect screen = Screen(game);
    const auto fitted = [&](int size, int most) { return std::min(static_cast<int>(static_cast<float>(size) * scale), most * 9 / 10); };

    auto state = std::make_unique<State>();
    State& s = *state;
    s.options = options;
    s.callbacks = std::move(callbacks);
    // From here on the destructor cleans up whatever was made.
    std::shared_ptr<ToolWindow> self(new ToolWindow(std::move(state)));
    const int width = fitted(options.width, screen.w), height = fitted(options.height, screen.h);
    s.window = SDL_CreateWindow(options.title.c_str(), width, height,
                                SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | (options.fitted ? 0 : SDL_WINDOW_RESIZABLE));
    if (s.window != nullptr) s.renderer = SDL_CreateRenderer(s.window, nullptr);
    if (s.renderer == nullptr) {
        std::cerr << "[ToolWindow] " << options.title << ": " << SDL_GetError() << std::endl;
        return nullptr;
    }
    SDL_SetRenderVSync(s.renderer, 0); // the game must not wait for this window
    if (!options.fitted)
        SDL_SetWindowMinimumSize(s.window, std::min(width, fitted(options.minWidth, screen.w)), std::min(height, fitted(options.minHeight, screen.h)));
    SDL_SetWindowPosition(s.window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    s.scale = scale;
    FsWindowIcon::Show(s.window);

    const Current current(s.context);
    s.context = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; // the game's context changes it too; see UpdateAll
    ImGui_ImplSDL3_InitForSDLRenderer(s.window, s.renderer);
    ImGui_ImplSDLRenderer3_Init(s.renderer);
    // ImGui turns this off and captures the mouse itself for a drag that leaves the window. But the game's context lets
    // go of it in every frame, because nothing is dragged there.
    SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE, "1");
    g_windows.push_back(self);
    aurora_set_events_while_paused(true);
    return self;
}

bool ToolWindow::HandleEvent(const SDL_Event& event) {
    using namespace tool_window_detail;
    SDL_Window* const target = SDL_GetWindowFromEvent(&event);
    if (target == nullptr) return false;
    for (const std::shared_ptr<ToolWindow>& window : std::vector(g_windows)) {
        State& s = *window->state_;
        if (s.window != target) continue;
        s.awake = Clock::now() + std::chrono::milliseconds(300); // ImGui can take a few pictures to settle
        const Current current(s.context);
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            if (s.callbacks.closing) s.callbacks.closing(*window);
            else window->close();
        } else if (!s.callbacks.event || !s.callbacks.event(*window, event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        return true;
    }
    return false;
}

void ToolWindow::UpdateAll() {
    using namespace tool_window_detail;
    if (g_updating || g_windows.empty()) return;
    g_updating = true;
    SDL_Window* const game = aurora_get_window();
    const bool gameFills = game != nullptr && (SDL_GetWindowFlags(game) & SDL_WINDOW_FULLSCREEN) != 0;
    for (const std::shared_ptr<ToolWindow>& window : std::vector(g_windows)) {
        State& s = *window->state_;
        if (s.closed) continue;
        const SDL_WindowFlags flags = SDL_GetWindowFlags(s.window);
        if ((flags & SDL_WINDOW_MINIMIZED) != 0) continue;
        // The game waits for each picture of this window. So it is only drawn all the time while someone uses it, and
        // now and then for what changes by itself, such as a download. What nobody can see can take long to show.
        const auto now = Clock::now();
        const bool hidden = s.shown && (flags & SDL_WINDOW_OCCLUDED) != 0;
        const bool used = !s.shown || now < s.awake || std::ranges::any_of(s.context->IO.MouseDown, std::identity{});
        if (now - s.last < std::chrono::milliseconds(hidden ? 500 : used ? 14 : 200)) continue;
        s.last = now;
        // A game that fills the screen would cover the window, unless it belongs to the game.
        if (gameFills != s.overGame) {
            s.overGame = gameFills;
            SDL_SetWindowParent(s.window, gameFills ? game : nullptr);
        }
        // A fitted window follows its contents, which grow with the scale. A maximized one waits until it is not.
        if (const float scale = window->scale(); !s.options.fitted && s.shown && scale != s.scale &&
                                                 (flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0) {
            const auto least = [&](int size) { return static_cast<int>(static_cast<float>(size) * s.scale); };
            KeepSize(s.window, scale / s.scale, {least(s.options.minWidth), least(s.options.minHeight)});
            s.scale = scale;
        }

        const Current current(s.context);
        try {
            if (s.callbacks.prepare) s.callbacks.prepare(*window);
            if (s.closed) continue;
            if (!ImGui::GetIO().Fonts->IsBuilt()) ImGui_ImplSDLRenderer3_DestroyFontsTexture();
        } catch (const std::exception& e) {
            std::cerr << "[ToolWindow] " << s.options.title << ": " << e.what() << std::endl;
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        try {
            s.callbacks.draw(*window);
        } catch (const std::exception& e) {
            std::cerr << "[ToolWindow] " << s.options.title << ": " << e.what() << std::endl;
        }
        const int cursor = SDL_GetMouseFocus() == s.window ? static_cast<int>(ImGui::GetMouseCursor()) : -2;
        ImGui::Render();
        if (s.closed) continue;

        if (cursor != s.cursor) {
            if (cursor >= 0) {
                SDL_Cursor*& look = s.cursors[static_cast<size_t>(cursor)];
                if (look == nullptr) look = SDL_CreateSystemCursor(CursorFor(cursor));
                SDL_SetCursor(look);
                SDL_ShowCursor();
            } else {
                SDL_SetCursor(SDL_GetDefaultCursor());
            }
            s.cursor = cursor;
        }

        SDL_SetRenderDrawColor(s.renderer, 240, 240, 240, 255);
        SDL_RenderClear(s.renderer);
        // On a Retina screen a window has more pixels than points. ImGui only scales the clipping to that, not the shapes.
        const ImVec2 density = ImGui::GetDrawData()->FramebufferScale;
        SDL_SetRenderScale(s.renderer, density.x, density.y);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), s.renderer);
        ++s.frames;
        // A fitted window only knows its size after ImGui has drawn it a few times.
        const bool ready = !s.options.fitted || s.settled >= 2 || s.frames > 20;
        if (!s.shown && ready) {
            s.shown = true;
            if (s.options.fitted) {
                const SDL_DisplayID display = SDL_GetDisplayForWindow(game != nullptr ? game : s.window);
                SDL_SetWindowPosition(s.window, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display));
            }
            SDL_ShowWindow(s.window);
            SDL_RaiseWindow(s.window);
        }
        SDL_RenderPresent(s.renderer);
    }
    std::erase_if(g_windows, [](const auto& window) { return window->state_->closed; });
    aurora_set_events_while_paused(!g_windows.empty());
    g_updating = false;
}

bool ToolWindow::AnyOpen() { return !tool_window_detail::g_windows.empty(); }

bool ToolWindow::HasMouse() {
    SDL_Window* const focus = SDL_GetMouseFocus();
    return focus != nullptr && focus != aurora_get_window();
}

void ToolWindow::ShowGame() {
    if (SDL_Window* const game = aurora_get_window()) {
        if ((SDL_GetWindowFlags(game) & SDL_WINDOW_MINIMIZED) != 0) SDL_RestoreWindow(game);
        SDL_RaiseWindow(game);
    }
}

void ToolWindow::close() {
    state_->closed = true;
    SDL_HideWindow(state_->window);
}

bool ToolWindow::open() const { return !state_->closed; }

void ToolWindow::raise() {
    if (!state_->shown) return; // it comes to the front when it appears
    if ((SDL_GetWindowFlags(state_->window) & SDL_WINDOW_MINIMIZED) != 0) SDL_RestoreWindow(state_->window);
    SDL_RaiseWindow(state_->window);
}

void ToolWindow::setTitle(const std::string& title) {
    if (title == state_->options.title) return;
    state_->options.title = title;
    SDL_SetWindowTitle(state_->window, title.c_str());
}

void ToolWindow::fit(float width, float height) {
    State& s = *state_;
    const int w = std::max(1, static_cast<int>(std::ceil(std::min(width, maxWidth()))));
    const int h = std::max(1, static_cast<int>(std::ceil(std::min(height, maxHeight()))));
    if (w == s.fitWidth && h == s.fitHeight) {
        ++s.settled;
        return;
    }
    s.settled = 0;
    s.fitWidth = w;
    s.fitHeight = h;
    SDL_SetWindowSize(s.window, w, h);
}

float ToolWindow::width() const {
    int w = 0, h = 0;
    SDL_GetWindowSize(state_->window, &w, &h);
    return static_cast<float>(w);
}

float ToolWindow::height() const {
    int w = 0, h = 0;
    SDL_GetWindowSize(state_->window, &w, &h);
    return static_cast<float>(h);
}

float ToolWindow::pixels() const {
    const float density = SDL_GetWindowPixelDensity(state_->window);
    return density > 0.0f ? density : 1.0f;
}

float ToolWindow::scale() const { return std::max(SDL_GetWindowDisplayScale(state_->window) / pixels(), 1.0f); }

float ToolWindow::maxWidth() const { return static_cast<float>(tool_window_detail::Screen(state_->window).w) * 0.95f; }

float ToolWindow::maxHeight() const {
    // Room for the title bar.
    return static_cast<float>(tool_window_detail::Screen(state_->window).h) * 0.9f;
}
