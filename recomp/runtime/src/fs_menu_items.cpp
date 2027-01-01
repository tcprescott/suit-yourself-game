// What is in the menu bar. To add something, put it here; Windows, macOS and Linux all follow. An item opens a
// window with FsMenu::Window, or does something at once with Command, Toggle, Choice or Submenu.
//
// Where things go:
//   Game     what a player does besides playing: people, boards, online play
//   View     how the picture looks
//   Options  settings
//   Tools    making and changing things
//   Help     about the program
//
// The letter after & chooses an item, so each may appear only once in a menu.
#include "fs_menu.h"

#include "board_editor.h"
#include "fs_chatter.h"
#include "fs_game_hold.h"
#include "fs_downloads.h"
#include "fs_jump.h"
#include "fs_match_log.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "fs_mods.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_party.h"
#include "fs_privacy.h"
#include "fs_quick_chat.h"
#include "fs_report.h"
#include "fs_seats.h"
#include "fs_settings.h"
#include "fs_speed.h"
#include "fs_unlock.h"
#include "fs_update.h"
#include "mod_editor.h"
#include "runtime_config.h"
#include "tool_window.h"

#include <SDL3/SDL_misc.h>
#include <imgui.h>

#include <array>
#include <cstdio>
#include <string>

namespace FsMenu {

void OpenFolder(const std::filesystem::path& folder) {
    const auto text = folder.generic_u8string();
    std::string url;
#if defined(_WIN32)
    url.assign(text.begin(), text.end()); // Windows opens a plain path
#else
    url = "file://";
    for (const char8_t c : text) {
        const auto byte = static_cast<unsigned char>(c);
        const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
                           byte == '/' || byte == '-' || byte == '_' || byte == '.';
        std::array<char, 4> code{};
        std::snprintf(code.data(), code.size(), plain ? "%c" : "%%%02X", byte);
        url += code.data();
    }
#endif
    SDL_OpenURL(url.c_str());
}

namespace detail {

enum class Page { Controls, Graphics, Sound };
Page g_page = Page::Controls;
bool g_turnPage = false;

void DrawOptions() {
    struct Tab {
        const char* name;
        Page page;
        void (*draw)();
    };
    static constexpr std::array<Tab, 3> kTabs{{{"Controls", Page::Controls, settings_overlay::DrawControlsPage},
                                               {"Graphics", Page::Graphics, settings_overlay::DrawGraphicsPage},
                                               {"Sound", Page::Sound, settings_overlay::DrawSoundPage}}};
    if (ImGui::BeginTabBar("pages")) {
        for (const Tab& tab : kTabs) {
            const ImGuiTabItemFlags flags = g_turnPage && tab.page == g_page ? ImGuiTabItemFlags_SetSelected : 0;
            if (!ImGui::BeginTabItem(tab.name, nullptr, flags)) continue;
            ImGui::Spacing();
            tab.draw();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    g_turnPage = false;
}

void OpenOptions(Page page) {
    g_page = page;
    g_turnPage = true;
    OpenWindow("Options", DrawOptions);
}

void DrawAbout() {
    ImGui::TextUnformatted("Suit Yourself");
    if (FsUpdate::IsTestBuild()) ImGui::Text("Build %s", FsUpdate::Current().c_str());
    else ImGui::Text("Version %s (build %s)", FsUpdate::Current().c_str(), FsUpdate::Commit().c_str());
    ImGui::Spacing();
    ImGui::TextUnformatted("Plays Fortune Street from your own copy of the game.\n"
                           "Not made or endorsed by Nintendo or Square Enix.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Built on WiiCompiled. Suit Yourself's own code and art are free software under the GNU GPL, version 3.\n"
                           "Parts by others keep their own licenses.\n"
                           "Fortune Street itself isn't covered by that license and remains under its owners' copyright.");
    ImGui::Spacing();
    ImGui::TextUnformatted("The credits are in the main menu, under Suit Yourself > About.");
}

void OpenDataFolder() { OpenFolder(RuntimeConfigFile::ApplicationDataDirectory()); }

void OpenUpdates() {
    FsUpdate::LookNow();
    OpenWindow("Updates", FsUpdate::DrawWindow);
}

void DrawMiis() {
    if (FsMiiMaker::IsOpen()) {
        ImGui::TextUnformatted("The Mii maker is open in the game's window.");
        return;
    }
    FsMiis::DrawSettings();
    if (!FsMiiMaker::IsOpen()) return;
    // It was just opened there.
    CloseWindow();
    ToolWindow::ShowGame();
}

Item ChatChoice(const char* label, FsChatter::Chat chat) {
    return Choice(label, FsChatter::Get() == chat, [chat] { FsChatter::Set(chat); });
}

Item StopWaiting() {
    Item item = Command("&Stop waiting", OnlineRoom::StopWaiting);
    item.enabled = OnlineRoom::CanStopWaiting();
    return item;
}

Item QuickChatList() {
    Item item = Command("&Quick chat", QuickChat::Toggle, "T");
    item.enabled = QuickChat::Ready();
    return item;
}

} // namespace detail

void OpenOptions() { detail::OpenOptions(detail::Page::Controls); }

std::vector<Item> Bar() {
    using detail::Page;
    std::vector<Item> bar;
    bar.push_back(Submenu("&Game", {
        // Later: "Play online" and a separator, "Replays" below Miis.
        Window("&Phones", "Phones", FsParty::DrawSettings),
        Window("&Boards", "Boards", FsDownloads::DrawBoards, FsDownloads::kBoardsSize),
        Window("&Miis", "Miis", detail::DrawMiis),
        Separator(),
        Window("P&layers", "Players", FsSeats::DrawWindow),
        Window("&Watching", "Watching", OnlineWatch::DrawWindow),
        detail::QuickChatList(),
        Toggle("Pa&use", GameHold::WantsPause(), [] { GameHold::SetPaused(!GameHold::WantsPause()); }),
        detail::StopWaiting(),
#if !defined(__APPLE__) // there it is in the program's own menu, with About
        Separator(),
        Command("E&xit", settings_overlay::AskToExit, "Alt+F4"),
#endif
    }));
    bar.push_back(Submenu("&View", {
        settings_overlay::FullScreenItem(),
        Separator(),
        settings_overlay::ResolutionMenu(),
        settings_overlay::FrameRateMenu(),
        settings_overlay::AspectRatioMenu(),
        settings_overlay::KeepAspectItem(),
        Window("Te&xture packs", "Texture packs", FsDownloads::DrawTextures, FsDownloads::kTexturesSize),
        Separator(),
        settings_overlay::ShowFpsItem(),
    }));
    bar.push_back(Submenu("&Options", {
        Window("Game s&peed", "Game speed", FsSpeed::DrawSettings),
        Toggle("&Unlock all boards and characters", FsUnlock::Everything(), [] { FsUnlock::Set(!FsUnlock::Everything()); }),
        Submenu("C&haracter chat", {
            detail::ChatChoice("&None", FsChatter::Chat::None),
            detail::ChatChoice("N&ormal", FsChatter::Chat::Normal),
            detail::ChatChoice("&Fast", FsChatter::Chat::Fast),
        }),
        Separator(),
        settings_overlay::MuteItem(),
        Separator(),
        Command("&Controls", [] { detail::OpenOptions(Page::Controls); }),
        Command("&Graphics", [] { detail::OpenOptions(Page::Graphics); }),
        Command("&Sound", [] { detail::OpenOptions(Page::Sound); }),
    }));
    bar.push_back(Submenu("&Tools", {
        Command("&Board editor", BoardEditor::Open),
        Window("&Mods", "Mods", FsMods::DrawSettings),
        Command("Mod &editor", [] { ModEditor::Open(); }),
        Separator(),
        Window("Match &log", "Match log", MatchLog::DrawSettings),
        Window("&Test menu", "Test menu", FsJump::DrawWindow, FsJump::kWindowSize),
    }));
    bar.push_back(Submenu("&Help", {
        Command("&Report a problem", FsReport::Open),
        Command("Check for &updates", detail::OpenUpdates),
        Command("Open &data folder", detail::OpenDataFolder),
        Window("Online a&greement", "Online agreement", FsPrivacy::DrawAgreement),
        Command("&Privacy policy", FsPrivacy::OpenPolicy),
#if !defined(__APPLE__)
        Separator(),
        Window("&About Suit Yourself", "About Suit Yourself", detail::DrawAbout),
#endif
    }));
    return bar;
}

void OpenAbout() {
    OpenWindow("About Suit Yourself", detail::DrawAbout);
}

} // namespace FsMenu
