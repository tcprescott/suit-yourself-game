// Puts libs/community in the game: downloads with the system's curl, the windows, and the texture pack in use.
#include "fs_downloads.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <dolphin/gx.h> // texture.hpp needs its types
#include <aurora/texture.hpp>
#include <imgui.h>
#include <toml.hpp>

#include "community/window.h"
#include "custom_boards.h"
#include "fs_menu.h"
#include "fs_pack_resolution.h"
#include "runtime_config.h"

namespace FsDownloads {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

namespace fs = std::filesystem;

// curl comes with Windows 10 and later and with macOS, and nearly every Linux has it. It knows the system's
// certificates and proxy, which our own code would have to learn on each of them.
std::string CurlPath() {
#if defined(_WIN32)
    // By its full path, so that no other curl.exe is started.
    const wchar_t* root = _wgetenv(L"SystemRoot");
    return RuntimeConfigFile::PathToUtf8(fs::path(root != nullptr ? root : L"C:\\Windows") / "System32" / "curl.exe");
#else
    return "curl";
#endif
}

// What curl's own words mean to a player. `output` has "curl: (6) Could not resolve host" for an error, and the
// number of the HTTP answer at the end.
std::string Explain(const std::string& output, bool& ok) {
    ok = false;
    const auto at = output.find("curl: (");
    if (at == std::string::npos) {
        ok = output.size() >= 3 && output[output.size() - 3] == '2';
        return ok ? "" : "The download didn't work. Try again later.";
    }
    const int code = std::atoi(output.c_str() + at + 7);
    switch (code) {
    case 5: case 6: case 7: return "The site can't be reached. Check your internet connection.";
    case 22: return output.find("404") != std::string::npos ? kNotThere
                                                            : "The site refused the download. Try again later.";
    case 23: return "The file can't be saved. The disk may be full.";
    case 28: return "The site takes too long to answer. Try again later.";
    case 35: case 60: case 77: return "No secure connection to the site could be made. Check the date and time of your computer.";
    case 63: return "The file is larger than it should be, so it was not downloaded.";
    default: return "The download didn't work (curl error " + std::to_string(code) + "). Try again later.";
    }
}

// With `headers`, only asks what the server says about the file, and saves that.
std::string Curl(const std::string& url, const fs::path& target, std::uint64_t limit, community::Progress& progress, bool headers) {
    std::error_code error;
    fs::remove(target, error);
    progress.done = 0;
#if defined(_WIN32)
    // This curl may not know every letter in a path, so it is started in the folder.
    const std::string file = RuntimeConfigFile::PathToUtf8(target.filename());
#else
    const std::string file = RuntimeConfigFile::PathToUtf8(target);
#endif
    const std::string curl = CurlPath(), most = std::to_string(limit);
    // -q: the player's own curl settings don't matter here. The rest: errors but no progress in the output, only
    // https, also after a redirect, and an end to downloads that hang.
    std::vector<const char*> args = {curl.c_str(), "-q", "--silent", "--show-error", "--fail", "--location", "--globoff",
                          "--proto", "=https", "--proto-redir", "=https", "--max-redirs", "5",
                          "--max-filesize", most.c_str(), "--connect-timeout", "20", "--speed-limit", "500", "--speed-time", "30",
                          "--user-agent", "SuitYourself", "--write-out", "%{http_code}", "--output", file.c_str()};
    if (headers) args.push_back("--head");
    args.insert(args.end(), {"--url", url.c_str(), nullptr});
    const SDL_PropertiesID how = SDL_CreateProperties();
    SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args.data()));
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#if defined(_WIN32)
    // No black window. SDL doesn't tell how such a process ended, so that is read from its output.
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    const std::string folder = RuntimeConfigFile::PathToUtf8(target.parent_path());
    SDL_SetStringProperty(how, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, folder.c_str());
#endif
    SDL_Process* process = SDL_CreateProcessWithProperties(how);
    SDL_DestroyProperties(how);
    if (process == nullptr) return "Downloads need the program curl, which could not be started: " + std::string(SDL_GetError());

    std::string output;
    SDL_IOStream* stream = SDL_GetProcessOutput(process);
    const auto read = [&] {
        char part[512];
        while (stream != nullptr) {
            const std::size_t got = SDL_ReadIO(stream, part, sizeof part);
            if (got == 0) break;
            if (output.size() < 10000) output.append(part, got);
        }
    };
    std::string problem;
    for (bool ended = false; !ended;) {
        ended = SDL_WaitProcess(process, false, nullptr);
        read();
        const auto size = fs::file_size(target, error);
        if (!error) progress.done = size;
        // Older versions of curl only stop if the site says beforehand how large the file is.
        if (!error && size > limit) problem = "The file is larger than it should be, so it was not downloaded.";
        if (progress.cancel) problem = "Stopped.";
        if (!problem.empty() && !ended) {
            SDL_KillProcess(process, true);
            SDL_WaitProcess(process, true, nullptr);
            break;
        }
        if (!ended) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    read();
    SDL_DestroyProcess(process);
    bool ok = false;
    if (problem.empty()) problem = Explain(output, ok);
    if (problem.empty() && !fs::exists(target, error)) problem = "The download didn't work. Try again later.";
    if (!problem.empty()) fs::remove(target, error);
    return problem;
}

std::string Fetch(const std::string& url, const fs::path& target, std::uint64_t limit, community::Progress& progress) {
    return Curl(url, target, limit, progress, false);
}

fs::path WorkFolder() { return RuntimeConfigFile::ApplicationDataDirectory() / "community"; }

std::optional<std::uint64_t> Measure(const std::string& url, community::Progress& progress) {
    const fs::path file = WorkFolder() / "headers.txt";
    constexpr std::uint64_t kAny = std::uint64_t{1} << 40; // the limit is for downloads; here a large size is the answer
    if (!Curl(url, file, kAny, progress, true).empty()) return std::nullopt;
    std::string text;
    if (std::ifstream in(file, std::ios::binary); in) {
        text.resize(20000);
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<std::size_t>(in.gcount()));
    }
    std::error_code error;
    fs::remove(file, error);
    return community::sizeInHeaders(text);
}

community::Boards& Boards() {
    static community::Boards boards(CustomBoards::Folder(), WorkFolder(), Fetch, Measure);
    return boards;
}
community::Packs& Packs() {
    static community::Packs packs(RuntimeConfigFile::ApplicationDataDirectory() / "texture_packs", WorkFolder(), Fetch);
    return packs;
}

constexpr const char* kMediaNote =
    "Some of the music comes from other games, so think twice before you stream it.";

// ---- opened from the game's own screens ----

bool g_boardsOpened = false;
std::atomic<unsigned> g_boardsVersion{0};
bool g_fromGame = false;       // since OpenBoards, until the window is gone
Uint64 g_openedAt = 0, g_drawnAt = 0;
SDL_WindowID g_window = 0;     // where the boards were drawn
bool g_letGo = false;          // the window took the input; wait for the buttons before the game gets it

// Moving through the window with the arrow keys, and with a controller when that isn't playing the game. Without a
// window of its own, the page is drawn with the game's ImGui, which gets its flags back afterwards (0).
void UseKeys(ImGuiConfigFlags flags) {
    static ImGuiContext* context = nullptr;
    static ImGuiConfigFlags added = 0;
    if (context != ImGui::GetCurrentContext()) {
        if (flags == 0) return;
        context = ImGui::GetCurrentContext();
        added = 0;
    }
    ImGuiConfigFlags& now = ImGui::GetIO().ConfigFlags;
    now &= ~added;
    added = flags & ~now;
    now |= added;
}

bool GamepadHeld() {
    int count = 0;
    SDL_JoystickID* const ids = SDL_GetGamepads(&count);
    bool held = false;
    for (int i = 0; i < count && !held; ++i)
        if (SDL_Gamepad* const pad = SDL_GetGamepadFromID(ids[i]))
            for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT && !held; ++button)
                held = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(button));
    SDL_free(ids);
    return held;
}

void OpenUrl(const std::string& url) { SDL_OpenURL(url.c_str()); }

// ---- texture packs ----

std::string g_pack; // the one in use, by its id
std::optional<std::string> g_next; // to be used from the next picture on
aurora::texture::ReplacementGroup g_textures;
bool g_texturesOpened = false;
std::mutex g_dialogMutex;
std::string g_dialogPack, g_dialogError;
std::vector<fs::path> g_chosen;

void Show(const std::string& id) {
    aurora::texture::unregister_replacements(g_textures);
    g_textures = {};
    g_pack = id;
    // Below the button icons (fs_icons.cpp), which have to match the player's keyboard or controller.
    if (!id.empty()) g_textures = aurora::texture::load_replacement_directory(Packs().folder(id), {.priority = -1});
    FsPackResolution::PackChanged(!id.empty());
}

void Use(const std::string& id) {
    RuntimeConfigFile::WriteSetting("textures", "pack", "\"" + id + "\"");
    g_next = id; // not now, while a picture is being drawn with them
}

void SDLCALL FilesChosen(void*, const char* const* files, int) {
    const std::lock_guard lock(g_dialogMutex);
    if (files == nullptr) {
        g_dialogError = SDL_GetError();
        return;
    }
    for (; *files != nullptr; ++files) g_chosen.push_back(RuntimeConfigFile::PathFromUtf8(*files));
}

void ChooseFiles(const community::Pack& pack) {
    static const SDL_DialogFileFilter kZip[] = {{"Zip files", "zip"}};
    {
        const std::lock_guard lock(g_dialogMutex);
        g_dialogPack = pack.id;
        g_dialogError.clear();
        g_chosen.clear();
    }
    SDL_ShowOpenFileDialog(FilesChosen, nullptr, SDL_GetKeyboardFocus(), kZip, 1, nullptr, true);
}

} // namespace detail

std::string CurlProgram() { return detail::CurlPath(); }

void BetweenFrames() {
    using namespace detail;
    static bool started = false;
    if (!started) {
        started = true;
        try {
            const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
            if (file.contains("textures")) g_next = toml::find_or<std::string>(file.at("textures"), "pack", "");
        } catch (const std::exception&) {
            // No settings yet, or not readable: the game's own pictures.
        }
        if (g_next && Packs().installed().count(*g_next) == 0) g_next.reset();
        if (!g_next) FsPackResolution::PackChanged(false); // the pack's folder may be gone
    }
    if (g_boardsOpened && Boards().takeChanged()) {
        CustomBoards::Rescan();
        ++g_boardsVersion;
    }
    if (g_boardsOpened && ImGui::GetCurrentContext() != nullptr && SDL_GetTicks() - g_drawnAt > 500) UseKeys(0);
    // Until the window was opened there is nothing to wait for.
    if (g_texturesOpened && Packs().takeChanged()) {
        // A pack that just arrived is shown at once: that is what it was downloaded for.
        for (const auto& pack : community::packs())
            if (Packs().status(pack.id).step == community::Status::Step::Done) {
                Use(pack.id);
                Packs().clearStatus(pack.id);
            }
    }
    if (g_next) {
        Show(*g_next);
        g_next.reset();
    }
}

void OpenBoards() {
    using namespace detail;
    g_fromGame = true;
    g_openedAt = SDL_GetTicks();
    g_window = 0;
    FsMenu::OpenWindow("Boards", DrawBoards, kBoardsSize);
}

unsigned BoardsVersion() { return detail::g_boardsVersion; }

bool TakesInput() {
    using namespace detail;
    if (g_fromGame) {
        const Uint64 now = SDL_GetTicks();
        const bool opening = g_window == 0 && now - g_openedAt < 1000;
        SDL_Window* const front = SDL_GetKeyboardFocus();
        const bool inFront = g_window != 0 && front != nullptr && SDL_GetWindowID(front) == g_window;
        if (opening || inFront) return g_letGo = true;
        // A window that nobody can see is still drawn twice a second.
        if (now - std::max(g_openedAt, g_drawnAt) > 1500) g_fromGame = false;
    }
    // The press that closed the window must not reach the game as well.
    if (g_letGo && !GamepadHeld()) g_letGo = false;
    return g_letGo;
}

community::Boards& CommunityBoards() {
    detail::g_boardsOpened = true;
    return detail::Boards();
}
community::Packs& TexturePacks() {
    detail::g_texturesOpened = true;
    return detail::Packs();
}
std::string Download(const std::string& url, const std::filesystem::path& target, std::uint64_t limit, community::Progress& progress) {
    return detail::Fetch(url, target, limit, progress);
}
std::string CurrentPack() { return detail::g_next ? *detail::g_next : detail::g_pack; }
void UsePack(const std::string& id) { detail::Use(id); }

void DrawBoards() {
    using namespace detail;
    g_boardsOpened = true;
    g_drawnAt = SDL_GetTicks();
    g_window = static_cast<SDL_WindowID>(reinterpret_cast<std::uintptr_t>(ImGui::GetMainViewport()->PlatformHandle));
    UseKeys(ImGuiConfigFlags_NavEnableKeyboard | (g_fromGame ? ImGuiConfigFlags_NavEnableGamepad : 0));
    static community::BoardsWindow window(Boards());
    static int lastFrame = -10;
    // Opened, perhaps with a new ImGui context that counts from 0 again.
    if (const int frame = ImGui::GetFrameCount(); frame != lastFrame && frame != lastFrame + 1) CustomBoards::Rescan();
    lastFrame = ImGui::GetFrameCount();
    if (ImGui::BeginTabBar("boards")) {
        if (ImGui::BeginTabItem("Community boards")) {
            ImGui::Spacing();
            window.draw({OpenUrl, CustomBoards::Problem, kMediaNote, g_fromGame ? FsMenu::CloseWindow : std::function<void()>()});
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Your boards")) {
            ImGui::Spacing();
            CustomBoards::DrawSettings();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void DrawTextures() {
    using namespace detail;
    static community::PacksWindow window(Packs());
    g_texturesOpened = true;
    std::vector<fs::path> chosen;
    std::string id, error;
    {
        const std::lock_guard lock(g_dialogMutex);
        chosen.swap(g_chosen);
        id = g_dialogPack;
        error = g_dialogError;
    }
    for (const auto& pack : community::packs())
        if (!chosen.empty() && pack.id == id) Packs().add(pack, std::move(chosen)), chosen.clear();
    window.draw({OpenUrl, ChooseFiles, [] { return g_pack; }, Use});
    if (!error.empty()) ImGui::TextUnformatted(("The files could not be chosen: " + error).c_str());
}

} // namespace FsDownloads
