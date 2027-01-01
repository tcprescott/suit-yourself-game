// Asks GitHub which version is the newest. libs/community reads the answer (release.h): it only takes a version number
// from it, and everything that is shown or opened is made from that.
#include "fs_update.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include <SDL3/SDL_misc.h>
#include <imgui.h>
#include <toml.hpp>

#include "community/release.h"
#include "community/worker.h"
#include "fs_downloads.h"
#include "fs_privacy.h"
#include "runtime_config.h"
#include "runtime_log.h"

#if __has_include("fs_build_name.h")
#include "fs_build_name.h" // written by setup.sh
#endif
#ifndef FS_BUILD_NAME
#define FS_BUILD_NAME ""
#endif
#ifndef FS_BUILD_COMMIT
#define FS_BUILD_COMMIT ""
#endif

namespace FsUpdate {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {
namespace fs = std::filesystem;

constexpr const char* kSection = "updates";
constexpr const char* kName = "look";
constexpr std::uint64_t kLargestAnswer = 1024 * 1024;
constexpr auto kEvery = std::chrono::hours(20); // so that someone who plays every evening hears of it every day
#if defined(_WIN32)
constexpr auto kSystem = community::System::Windows;
#elif defined(__APPLE__)
constexpr auto kSystem = community::System::Mac;
#else
constexpr auto kSystem = community::System::Linux;
#endif

const std::string& BuildName() {
    static const std::string name = [] {
        const char* const test = std::getenv("FS_TEST_VERSION");
        return std::string(test != nullptr ? test : FS_BUILD_NAME);
    }();
    return name;
}
const std::optional<community::Version>& Own() {
    static const auto version = community::readVersion(BuildName());
    return version;
}

std::mutex g_lock; // for these
std::optional<community::Release> g_newest;
std::string g_problem;
bool g_looking = false;

// The last answer that could be read. Its date is when it came.
fs::path AnswerFile() { return RuntimeConfigFile::ApplicationDataDirectory() / "updates" / "newest.json"; }

std::optional<community::Release> Read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    return community::readRelease(text, kSystem);
}

bool TimeToLook() {
    std::error_code error;
    const auto came = fs::last_write_time(AnswerFile(), error);
    if (error) return true;
    const auto age = fs::file_time_type::clock::now() - came;
    return age < age.zero() || age > kEvery;
}

struct Looker {
    community::Progress progress;
    community::Worker worker; // ends before the rest does
    ~Looker() { progress.cancel = true; }
};

void Look(community::Progress& progress) {
    const fs::path file = AnswerFile(), arriving = file.parent_path() / "arriving.json";
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    std::string problem = community::kHasReleases
        ? FsDownloads::Download(community::kReleaseAddress, arriving, kLargestAnswer, progress) : FsDownloads::kNotThere;
    if (problem == FsDownloads::kNotThere) problem = "No version has been released yet.";
    std::optional<community::Release> found;
    if (problem.empty()) {
        found = Read(arriving);
        if (found) fs::rename(arriving, file, error);
        else fs::remove(arriving, error);
        if (!found) problem = "There is no new version for this computer yet. Try again later.";
    }
    RT_LOG(RT_TAG_RUNTIME) << "Updates: " << (found ? "the newest version is " + found->version.text() : problem) << std::endl;
    const std::lock_guard lock(g_lock);
    if (found) g_newest = std::move(found);
    g_problem = std::move(problem);
    g_looking = false;
}

bool LoadOn() {
    try {
        return toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), kSection, kName, true);
    } catch (const std::exception&) {
        return true; // No settings yet, or a broken file, which other code reports.
    }
}
bool g_on = false; // for the game thread, which also draws the windows
bool g_loaded = false;
} // namespace detail

bool IsOn() {
    if (!std::exchange(detail::g_loaded, true)) detail::g_on = detail::LoadOn();
    return detail::g_on;
}

void SetOn(bool on) {
    IsOn();
    detail::g_on = on;
    RuntimeConfigFile::WriteSetting(detail::kSection, detail::kName, on ? "true" : "false");
    if (on) return;
    const std::lock_guard lock(detail::g_lock);
    detail::g_newest.reset(); // the title screen shouldn't go on about it
}

void EveryFrame() {
    using namespace detail;
    static bool started = false, looked = false;
    if (looked || IsTestBuild() || !IsOn()) return;
    if (!std::exchange(started, true)) {
        if (auto known = Read(AnswerFile())) {
            const std::lock_guard lock(g_lock);
            g_newest = std::move(known);
        }
    }
    if (!FsPrivacy::Accepted()) return; // It may still come, while the game runs.
    looked = true;
    if (TimeToLook()) LookNow();
}

void LookNow() {
    using namespace detail;
    {
        const std::lock_guard lock(g_lock);
        if (std::exchange(g_looking, true)) return;
        g_problem.clear();
    }
    static Looker looker;
    looker.worker.add([] { Look(looker.progress); });
}

bool Looking() {
    const std::lock_guard lock(detail::g_lock);
    return detail::g_looking;
}
std::string Problem() {
    const std::lock_guard lock(detail::g_lock);
    return detail::g_problem;
}
std::string Newest() {
    const std::lock_guard lock(detail::g_lock);
    return detail::g_newest ? detail::g_newest->version.text() : std::string();
}
std::string Newer() {
    const std::lock_guard lock(detail::g_lock);
    return detail::g_newest && detail::Own() && detail::g_newest->version > *detail::Own() ? detail::g_newest->version.text() : std::string();
}
bool IsTestBuild() { return !detail::Own(); }
std::string Commit() { return FS_BUILD_COMMIT; }
std::string Current() { return detail::Own() ? detail::Own()->text() : detail::BuildName(); }

std::string Page() {
    const std::lock_guard lock(detail::g_lock);
    return detail::g_newest ? detail::g_newest->page : community::kReleasePage;
}
bool OpenPage() { return SDL_OpenURL(Page().c_str()); }

void DrawWindow() {
    ImGui::TextUnformatted(((IsTestBuild() ? "This is a test build: " : "You have version ") + Current()).c_str());
    const std::string newer = Newer(), newest = Newest(), problem = Problem();
    if (Looking()) ImGui::TextUnformatted("Looking for a newer one...");
    else if (!newer.empty()) ImGui::TextUnformatted(("Version " + newer + " is out.").c_str());
    else if (!problem.empty()) ImGui::TextUnformatted(problem.c_str());
    else if (newest.empty()) ImGui::NewLine();
    else ImGui::TextUnformatted(IsTestBuild() ? ("The newest version is " + newest + ".").c_str() : "That is the newest one.");
    ImGui::Spacing();
    static bool failed = false;
    if (!newer.empty() || (IsTestBuild() && !newest.empty())) {
        if (ImGui::Button("Open the download page")) failed = !OpenPage();
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(Looking());
    if (ImGui::Button("Look again")) LookNow();
    ImGui::EndDisabled();
    if (failed) ImGui::TextUnformatted(("No browser could be opened. The page is " + Page()).c_str());
    if (!newer.empty()) ImGui::TextUnformatted("Close the game before you open the new installer. Your saves and settings stay.");
    ImGui::Spacing();
    bool on = IsOn();
    if (ImGui::Checkbox("Look for new versions once a day", &on)) SetOn(on);
    if (on && !FsPrivacy::Accepted()) ImGui::TextUnformatted("It starts once you accept the online agreement, which is in the Help menu.");
    ImGui::TextDisabled("This asks GitHub for the newest version, and sends nothing about you or your game.");
}

} // namespace FsUpdate
