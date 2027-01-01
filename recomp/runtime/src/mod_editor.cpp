#include "mod_editor.h"

#include "aurora_events.h"
#include "fs_menu.h"
#include "fs_mod_check.h"
#include "fs_mod_events.h"
#include "fs_mods.h"
#include "tool_window.h"

#include <modeditor/editor.h>
#include <imgui.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace ModEditor {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

using Clock = std::chrono::steady_clock;

std::shared_ptr<ToolWindow> g_window;
std::unique_ptr<modeditor::Editor> g_editor;
bool g_exitAfterwards = false; // the player closed the game, and is being asked about unsaved changes
Clock::time_point g_lastDraw;

std::string ToUtf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

std::vector<modeditor::ModEntry> Mods() {
    using State = modeditor::ModEntry::State;
    using FsMods::Listed;
    std::vector<modeditor::ModEntry> mods;
    for (const auto& mod : FsMods::List()) {
        if (mod.script.empty()) continue;
        mods.push_back({mod.name, ToUtf8(mod.script),
                        mod.state == Listed::State::On    ? State::Running
                        : mod.state == Listed::State::Off ? State::SwitchedOff
                                                          : State::NotLoaded,
                        mod.problem});
    }
    return mods;
}

void Prepare(ToolWindow& window) {
    // A new scale clears all fonts there are, so both come back then.
    FsMenu::BetweenFrames(window.scale(), window.pixels());
    const float density = window.scale() * window.pixels();
    modeditor::Editor::loadFont(std::round(17.0f * density), density);
}

void Draw(ToolWindow& window) {
    g_lastDraw = Clock::now();
    const float scale = window.scale();
    ImGui::GetIO().FontGlobalScale = scale;
    FsMenu::PushStyle(scale);
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("editor", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    const bool open = g_editor->draw();
    ImGui::End();
    FsMenu::PopStyle();
    if (!g_editor->leaving()) g_exitAfterwards = false; // they chose to stay
    if (open) return;
    window.close();
    g_window.reset();
    FsMods::OnPrint(nullptr);
    g_editor.reset();
    if (g_exitAfterwards) ExitForAuroraWindowClose();
}

void Make() {
    modeditor::Host host;
    host.folder = ToUtf8(FsMods::ModsFolder());
    for (const FsMods::ModEvent& event : FsMods::kModEvents) host.events.push_back({event.name, event.arguments, event.about});
    host.mods = Mods;
    host.playerFields = ModCheck::Offered().playerFields;
    host.squareFields = ModCheck::Offered().squareFields;
    host.matchFields = ModCheck::Offered().matchFields;
    host.check = [](const std::string& name, const std::string& source) {
        return [check = std::make_shared<ModCheck::Check>(name, source)](std::vector<modeditor::Finding>& out) {
            const bool done = check->step(3);    // milliseconds of each frame, because the game goes on meanwhile
            for (const auto& each : check->report().findings) out.push_back({each.line, each.error, each.words});
            return done;
        };
    };
    host.saved = FsMods::Reload;
    host.openFolder = [] { FsMenu::OpenFolder(FsMods::ModsFolder()); };
    g_exitAfterwards = false;
    g_lastDraw = Clock::now();
    g_editor = std::make_unique<modeditor::Editor>(std::move(host));
    ToolWindow::Options options;
    options.title = "Mod editor - Suit Yourself";
    options.width = 1100;
    options.height = 680;
    options.minWidth = 700;
    options.minHeight = 400;
    ToolWindow::Callbacks callbacks;
    callbacks.prepare = Prepare;
    callbacks.draw = Draw;
    callbacks.closing = [](ToolWindow&) {
        if (g_editor && !g_editor->leaving()) g_editor->leave();
    };
    g_window = ToolWindow::Open(options, std::move(callbacks));
    if (!g_window) return g_editor.reset();
    FsMods::OnPrint([](const std::string& name, const std::string& line) { g_editor->print(name, line); });
}

} // namespace detail

void Open(const std::string& mod) {
    using namespace detail;
    if (g_window) g_window->raise();
    else Make();
    if (g_editor && !mod.empty()) g_editor->open(mod);
}

bool HoldExit() {
    using namespace detail;
    // As in the board editor: if nothing is being drawn, the player can't see the question, so let them out.
    if (!g_editor || !g_editor->unsaved()) return false;
    if (g_exitAfterwards && Clock::now() - g_lastDraw > std::chrono::seconds(2)) return false;
    if (!g_editor->leaving()) g_editor->leave();
    g_exitAfterwards = true;
    g_lastDraw = Clock::now();
    g_window->raise();
    return true;
}

} // namespace ModEditor
