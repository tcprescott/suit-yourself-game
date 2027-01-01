// community_shot: the windows for community boards and texture packs without the game, a window or a graphics card.
// It runs the game's own code for them (fs_downloads.cpp) with real downloads, and saves pictures.
//
// Built by community_shot.sh, which also serves a copy of the site from this computer.
//   community_shot STEP...
// Steps: those of menu_shot, and  boards  textures  text:WORDS  wheel:N  seconds:N
//        from-game (as the game's own screens open the boards)  press:KEY (GamepadDpadDown, Enter...)  open?  new-context
//        zips:FILE (as if chosen in the file dialog for the pack that has no download of its own)
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include "community/window.h"
#include "custom_boards.h"
#include "runtime_config.h"

#include "../runtime/src/fs_downloads.cpp"

#include <aurora/texture.hpp>
#include <cstdlib>
#include <memory>
#include <set>

namespace {
std::set<std::filesystem::path> g_seen;
}

// What the game has for these.
namespace CustomBoards {
std::filesystem::path Folder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "boards"; }
void Rescan() {
    g_seen.clear();
    std::error_code error;
    for (std::filesystem::directory_iterator it(Folder(), error), end; !error && it != end; it.increment(error)) g_seen.insert(it->path());
}
std::string Problem(const std::filesystem::path& folder) {
    return folder.filename() == "insideout" ? "Square 12 names a square that isn't there." : "";
}
void DrawSettings() { ImGui::Text("%d custom boards in the Free Play list.", static_cast<int>(g_seen.size())); }
} // namespace CustomBoards

namespace aurora::texture {
ReplacementGroup load_replacement_directory(const std::filesystem::path& root, ReplacementOptions) {
    std::printf("textures from %s\n", root.filename().string().c_str());
    ReplacementGroup group;
    group.registrations.resize(1);
    return group;
}
void unregister_replacements(const ReplacementGroup& group) {
    if (!group.registrations.empty()) std::printf("textures off\n");
}
} // namespace aurora::texture

namespace FsPackResolution {
void PackChanged(bool) {}
} // namespace FsPackResolution

// The game's data is in $XDG_DATA_HOME.
int main(int argc, char** argv) {
    auto runner = std::make_unique<Runner>(1280, 720, 1.0f);
    const auto wait = [&](double seconds) {
        for (const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds); std::chrono::steady_clock::now() < end;) {
            FsDownloads::BetweenFrames();
            FsDownloads::TakesInput();
            runner->frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        }
    };
    for (int i = 1; i < argc; ++i) {
        const std::string step = argv[i];
        const std::string arg = step.substr(std::min(step.size(), step.find(':') + 1));
        if (step == "from-game") FsDownloads::OpenBoards();
        else if (step.rfind("press:", 0) == 0) { // a key or a controller's button, by ImGui's name for it
            ImGuiKey key = ImGuiKey_None;
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
                if (arg == ImGui::GetKeyName(static_cast<ImGuiKey>(k))) key = static_cast<ImGuiKey>(k);
            if (key == ImGuiKey_None) { std::printf("no key: %s\n", arg.c_str()); return 2; }
            ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_HasGamepad;
            ImGui::GetIO().AddKeyEvent(key, true);
            wait(0.05);
            ImGui::GetIO().AddKeyEvent(key, false);
        }
        else if (step == "new-context") { // as for a window that is closed and opened again
            FsMenu::CloseWindow();
            wait(0.1);
            runner.reset();
            runner = std::make_unique<Runner>(1280, 720, 1.0f);
        }
        else if (step == "open?") std::printf("window %s\n", FsMenu::Active() ? "open" : "closed");
        else if (step == "boards") FsMenu::OpenWindow("Boards", FsDownloads::DrawBoards, FsDownloads::kBoardsSize);
        else if (step == "textures") FsMenu::OpenWindow("Texture packs", FsDownloads::DrawTextures, FsDownloads::kTexturesSize);
        else if (step.rfind("text:", 0) == 0) ImGui::GetIO().AddInputCharactersUTF8(arg.c_str());
        else if (step.rfind("wheel:", 0) == 0) ImGui::GetIO().AddMouseWheelEvent(0, std::strtof(arg.c_str(), nullptr));
        else if (step.rfind("seconds:", 0) == 0) wait(std::atof(arg.c_str()));
        else if (step.rfind("zips:", 0) == 0) {
            const char* files[] = {arg.c_str(), nullptr};
            FsDownloads::detail::g_dialogPack = "hq";
            FsDownloads::detail::FilesChosen(nullptr, files, 0);
        } else if (!runner->step(step)) {
            std::printf("can't do: %s\n", step.c_str());
            return 2;
        }
        wait(0.05);
    }
    return 0;
}
