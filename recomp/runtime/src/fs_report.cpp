// Collects a problem report, and its window. What is taken out of the logs, and how, is in fs_report_text.cpp.
#include "fs_report.h"

#include "fs_host_trace.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_timer.h>
#include <imgui.h>

#include "community/gzip.h"
#include "fs_downloads.h"
#include "fs_match_log.h"
#include "fs_miis.h"
#include "fs_mods.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_party.h"
#include "fs_privacy.h"
#include "fs_report_send.h"
#include "fs_report_text.h"
#include "fs_seats.h"
#include "runtime_config.h"
#include "runtime_log.h"

#if __has_include("fs_build_name.h")
#include "fs_build_name.h" // written by setup.sh
#endif

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace FsReport {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {

namespace fs = std::filesystem;
using ReportText::Cleaner;
using ReportText::Section;

// server/inbox/README.md says for how long, and players have to be told the same.
constexpr int kKeepDays = 30, kKeepAtMost = 90, kBackupWeeks = 4;
constexpr std::size_t kMostPacked = 1'500'000;    // the inbox takes no more

#ifdef FS_BUILD_NAME
const std::string kBuild = FS_BUILD_NAME;
const std::string kBuildNumber = std::to_string(FS_BUILD_NUMBER);
#else
const std::string kBuild = "unknown", kBuildNumber = "0";
#endif

constexpr const char* kPrivateFile = "private-words.txt";
constexpr const char* kOfferedFile = "report-offered";

unsigned long ProcessId() {
#if defined(_WIN32)
    return static_cast<unsigned long>(::_getpid());
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

fs::path Logs() { return RuntimeConfigFile::ApplicationDataDirectory() / "Logs"; }

// The folder with the log of this run, which main.cpp made.
const fs::path& OwnFolder() {
    static const fs::path own = [] {
        fs::path newest;
        long long latest = -1;
        for (const auto& run : ReportText::Runs(Logs(), 0)) {
            if (!run.folder.filename().string().ends_with("_pid" + std::to_string(ProcessId())) || run.started <= latest) continue;
            newest = run.folder;
            latest = run.started;
        }
        return newest;
    }();
    return own;
}

// The whole file, or the beginning and the end of a very long one.
std::string Read(const fs::path& path) {
    constexpr std::streamoff kFirst = 1 << 20, kLast = 7 << 20;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const std::streamoff size = in.tellg();
    const auto part = [&in](std::streamoff at, std::streamoff length) {
        std::string text(static_cast<std::size_t>(std::max<std::streamoff>(length, 0)), '\0');
        in.seekg(at);
        in.read(text.data(), static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
        return text;
    };
    if (size <= kFirst + kLast) return part(0, size);
    // The end begins in the middle of a line, perhaps in the middle of a name.
    std::string end = part(size - kLast, kLast);
    end.erase(0, end.find('\n') == std::string::npos ? end.size() : end.find('\n') + 1);
    std::string beginning = part(0, kFirst);
    beginning.erase(beginning.rfind('\n') == std::string::npos ? 0 : beginning.rfind('\n') + 1);
    return beginning + "(the middle of this file is left out)\n" + end;
}

std::string Time(long long seconds, const char* format, bool local) {
    const auto time = static_cast<std::time_t>(seconds);
    const std::tm* parts = local ? std::localtime(&time) : std::gmtime(&time);
    std::array<char, 64> text{};
    if (parts == nullptr || std::strftime(text.data(), text.size(), format, parts) == 0) return "unknown time";
    return text.data();
}

// ---- What is private ----

// The names of people and the codes of rooms since the game started. A crash leaves no time to write them down, so they
// go to a file beside the log at once.
struct Private {
    std::set<std::string> names, codes;
};
Private g_private;

void Note(std::set<std::string>& list, const std::string& kind, const std::string& word) {
    if (word.empty() || word.find('\n') != std::string::npos || ReportText::IsGameName(word) || !list.insert(word).second) return;
    if (OwnFolder().empty()) return;
    const fs::path path = OwnFolder() / kPrivateFile;
    std::error_code error;
    const bool fresh = !fs::exists(path, error);
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (fresh) out << "# Names and room codes of this run. Problem reports leave them out. Don't send this file to anybody.\n";
    out << kind << ' ' << word << '\n';
}

void Gather() {
    const auto name = [](const std::string& word) { Note(g_private.names, "name", word); };
    const auto code = [](const std::string& word) { Note(g_private.codes, "code", word); };
    name(OnlineRoom::Name());
    code(OnlineRoom::Code());
    for (const std::string& player : OnlineRoom::Players()) name(player);
    for (const std::string& watcher : OnlineWatch::Names()) name(watcher);
    for (const auto& watcher : OnlineWatch::Asking()) name(watcher.name);
    code(OnlineWatch::OwnCode());
    if (FsParty::On()) {
        const auto room = FsParty::Look();
        code(room.code);
        for (const auto& place : room.places)
            if (place.taken) {
                name(place.name);
                for (const std::string& person : place.people) name(person);
            }
    }
    for (int seat = 0; seat < 4; ++seat) {
        const auto who = FsSeats::Who(seat);
        if (who != FsSeats::Plays::Nobody && who != FsSeats::Plays::Computer) name(MatchLog::PlayerName(seat));
    }
    for (const auto& mii : FsMiis::List()) name(mii.name);
}

void ReadPrivate(const fs::path& run, Private& to) {
    std::ifstream in(run / kPrivateFile, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with("name ")) to.names.insert(line.substr(5));
        if (line.starts_with("code ")) to.codes.insert(line.substr(5));
    }
}

std::string Environment(const char* name) {
#if defined(_WIN32)
    const std::wstring wide(name, name + std::char_traits<char>::length(name));
    const wchar_t* value = _wgetenv(wide.c_str());
    return value != nullptr ? RuntimeConfigFile::PathToUtf8(fs::path(value)) : std::string{};
#else
    const char* value = std::getenv(name);
    return value != nullptr ? value : "";
#endif
}

Cleaner MakeCleaner(const fs::path& run) {
    Private all = g_private;
    if (!run.empty()) ReadPrivate(run, all);
    Cleaner cleaner;
    std::size_t number = 0;
    for (const std::string& name : all.names) cleaner.word(name, "<name " + std::to_string(++number) + ">");
    for (const std::string& code : all.codes) cleaner.word(code, "<room code>");
    // The log speaks of these all the time, and they say nothing about anybody.
    static constexpr std::array<const char*, 14> kUsual{"root", "user", "users", "admin", "administrator", "player", "game", "guest", "home", "public",
                                                        "owner", "default", "mac", "pc"};
    for (const char* variable : {"USER", "USERNAME", "LOGNAME", "COMPUTERNAME", "HOSTNAME"}) {
        const std::string value = Environment(variable);
        std::string lower = value;
        for (char& c : lower)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (value.size() > 1 && std::find(kUsual.begin(), kUsual.end(), lower) == kUsual.end()) cleaner.word(value, "<user>");
    }
    // Before this process hides it, main.cpp writes the home folder as ~ or %USERPROFILE%, also in the paths below it.
    const std::array<std::pair<fs::path, std::string>, 2> homes{{{Environment("HOME"), "~"}, {Environment("USERPROFILE"), "%USERPROFILE%"}}};
    const auto folder = [&](const fs::path& path, const char* instead) {
        if (path.empty()) return;
        cleaner.folder(RuntimeConfigFile::PathToUtf8(path), instead);
        for (const auto& [home, sign] : homes) {
            const fs::path below = home.empty() ? fs::path() : path.lexically_relative(home);
            if (!below.empty() && *below.begin() != ".." && below != ".") cleaner.folder(sign + "/" + RuntimeConfigFile::PathToUtf8(below), instead);
        }
    };
    folder(RuntimeConfigFile::ResolvedDvdRoot(), "<disc folder>");
    folder(RuntimeConfigFile::ApplicationDataDirectory(), "<data folder>");
    if (const auto program = RuntimeConfigFile::ExecutableDirectory()) folder(*program, "<program folder>");
    for (const auto& [home, sign] : homes)
        if (!home.empty()) cleaner.folder(RuntimeConfigFile::PathToUtf8(home), sign);
    return cleaner;
}

// ---- The report ----

struct About {
    std::string label;
    std::optional<ReportText::Run> run;    // none: this one
};

struct Report {
    std::vector<Section> sections;
    std::string computer;
    bool hasMatch = false;
};

std::string Mods() {
    std::string out;
    for (const auto& mod : FsMods::Loaded()) out += mod.name + " (script " + mod.hash + (mod.active ? "" : ", off") + ")\n";
    for (const std::string& name : FsMods::FileMods()) out += name + " (replaces files)\n";
    if (const std::string pack = FsDownloads::CurrentPack(); !pack.empty()) out += "Texture pack: " + pack + "\n";
    return out.empty() ? "none\n" : out;
}

Report Make(const About& about, bool withMatch) {
    Report report;
    const fs::path folder = about.run ? about.run->folder : OwnFolder();
    const Cleaner cleaner = MakeCleaner(folder);
    const std::string log = Read(folder / "console.log");
    report.computer = cleaner.clean(ReportText::Computer(log));
    if (about.run) report.sections.push_back({"Which run", std::string(about.run->frozen ? "One that froze" : about.run->crashed ? "One that crashed" : "An earlier one") + ", started " + Time(about.run->started, "%Y-%m-%d %H:%M UTC", false)});
    report.sections.push_back({"Computer", report.computer.empty() ? "The game stopped before it knew.\n" : report.computer});
    report.sections.push_back({"Mods and texture pack", cleaner.clean(Mods())});
    report.sections.push_back({"Settings", cleaner.clean(ReportText::Settings(Read(RuntimeConfigFile::ResolveConfigPath())))});

    std::error_code error;
    std::vector<fs::path> crashes;
    for (fs::directory_iterator file(folder, error), end; !error && file != end; file.increment(error)) {
        // crash_memory.txt has parts of the game's memory in it.
        const std::string name = file->path().filename().string();
        if (name.starts_with("crash_") && name != "crash_memory.txt" && (name.ends_with(".txt") || name.ends_with(".json"))) crashes.push_back(file->path());
    }
    std::sort(crashes.begin(), crashes.end());
    for (const fs::path& path : crashes)
        report.sections.push_back({path.filename().string(), ReportText::Shorten(ReportText::Console(Read(path), cleaner), 60'000, 20'000)});
    report.sections.push_back({"Log", ReportText::Shorten(ReportText::Console(log, cleaner), 60'000, 240'000)});

    const std::string match = ReportText::MatchLogName(log);
    if (match.empty()) return report;
    const fs::path path = MatchLog::Folder() / RuntimeConfigFile::PathFromUtf8(match + ".jsonl");
    report.hasMatch = fs::is_regular_file(path, error);
    if (!report.hasMatch || !withMatch) return report;
    fs::path text = path;
    text.replace_extension(".txt");
    const auto clean = ReportText::CleanMatch(Read(text), Read(path), cleaner);
    report.sections.push_back({"Match", ReportText::Shorten(clean.text, 20'000, 200'000)});
    // Only whole it can be played again.
    constexpr std::size_t kMost = 6u << 20;
    report.sections.push_back({"Match, to play again", clean.lines.size() <= kMost ? clean.lines : "(too long)\n"});
    return report;
}

std::string Finish(const Report& report, const std::string& description) {
    return ReportText::Compose(kBuild + " (" + kBuildNumber + ")", Time(std::time(nullptr), "%Y-%m-%d %H:%M UTC", false), description, report.sections);
}

// Returns where it is, or nothing.
fs::path Save(const std::string& text) {
    const fs::path folder = RuntimeConfigFile::ApplicationDataDirectory() / "reports";
    std::error_code error;
    fs::create_directories(folder, error);
    const std::string name = "Suit Yourself report " + Time(std::time(nullptr), "%Y-%m-%d %H-%M-%S", true);
    fs::path path = folder / (name + ".txt");
    for (int more = 2; fs::exists(path, error); ++more) path = folder / (name + " " + std::to_string(more) + ".txt");
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (out) return path;
    RT_LOG(RT_TAG_RUNTIME) << "the report could not be written to " << RuntimeConfigFile::PathToUtf8(folder) << std::endl;
    return {};
}

// What the inbox shows before the file is opened, and what may become public. In front of the packed report.
std::string Facts(const Report& report, const std::string& description, const std::string& id) {
#if defined(_WIN32)
    const char* const system = "Windows";
#elif defined(__APPLE__)
    const char* const system = "Mac";
#else
    const char* const system = "Linux";
#endif
    std::string details;
    for (const char* label : {"System: ", "Graphics card: "}) {
        const std::size_t at = report.computer.find(label);
        if (at == std::string::npos) continue;
        const std::size_t from = at + std::string(label).size();
        details += (details.empty() ? "" : ", ") + report.computer.substr(from, report.computer.find('\n', from) - from);
    }
    using ReportText::JsonText;
    return "{\"id\":" + JsonText(id) + ",\"what\":" + JsonText(description) + ",\"version\":" + JsonText(kBuild + " (" + kBuildNumber + ")") +
           ",\"system\":" + JsonText(system) + ",\"details\":" + JsonText(details) + "}\n";
}

// The same for each try, so that a report whose answer got lost doesn't arrive twice.
std::string NewId() {
    std::random_device random;
    std::string id;
    while (id.size() < 32) id += "0123456789abcdef"[random() % 16];
    return id;
}

const std::string& Agreement() {
    static const std::string text = "Your description, version, system and graphics card may be posted publicly on GitHub. The rest stays private, for the makers of "
                                    "Suit Yourself, and is deleted after " + std::to_string(kKeepDays) + " days, or at most " + std::to_string(kKeepAtMost) + " if it is still needed. "
                                    "Copies in our server's backups can last up to " + std::to_string(kBackupWeeks) + " weeks longer.";
    return text;
}

// ---- The window ----

std::optional<ReportText::Run> g_crash;    // to open the window with, once the game runs

struct Page {
    std::vector<About> about;
    int chosen = 0;
    bool withMatch = true;
    std::array<char, 4000> description{};
    Report report;
    std::string text;
    std::vector<std::size_t> lines;    // where each starts
    std::string savedText;
    fs::path saved;
    std::string message;
    std::string id, idText;            // of the text it was made for
    std::string sentText;
    std::shared_ptr<FsReportSend::Work> sending;
};
Page g_page;

void ShowText() {
    g_page.text = Finish(g_page.report, g_page.description.data());
    g_page.lines = {0};
    for (std::size_t at = 0; (at = g_page.text.find('\n', at)) != std::string::npos;) g_page.lines.push_back(++at);
}

void Remake() {
    g_page.report = Make(g_page.about[static_cast<std::size_t>(g_page.chosen)], g_page.withMatch);
    g_page.message.clear();
    ShowText();
}

void Begin(const std::optional<ReportText::Run>& crash) {
    Gather();
    g_page.about = {{"What happens now", {}}};
    g_page.chosen = 0;
    const auto runs = ReportText::Runs(Logs(), ProcessId());
    const auto add = [](const ReportText::Run& run) {
        g_page.about.push_back({std::string(run.frozen ? "The game that froze on " : run.crashed ? "The crash on " : "The game on ") + Time(run.started, "%Y-%m-%d, started at %H:%M", true), run});
    };
    for (std::size_t i = 0; i < runs.size() && g_page.about.size() < 8; ++i) {
        // The last run in any case: a game that somebody closed by force within seconds, or that froze while it started, leaves no other mark.
        if (i != 0 && !runs[i].crashed) continue;
        add(runs[i]);
        if (crash && runs[i].folder == crash->folder) g_page.chosen = static_cast<int>(g_page.about.size()) - 1;
    }
    Remake();
}

bool SaveOnce() {
    // The time in the first lines is that of the last change, so the same report isn't saved twice.
    if (g_page.savedText == g_page.text && !g_page.saved.empty()) return true;
    g_page.saved = Save(g_page.text);
    g_page.savedText = g_page.saved.empty() ? "" : g_page.text;
    if (g_page.saved.empty()) g_page.message = "The report could not be saved. Is the disk full?";
    return !g_page.saved.empty();
}

void StartSending() {
    const std::string packed = community::Gzip(g_page.text);
    if (packed.empty() || packed.size() > kMostPacked) {
        // What is sent is what the window shows, so the player looks at it again.
        const bool match = g_page.report.hasMatch && g_page.withMatch;
        if (match) {
            g_page.withMatch = false;
            Remake();
        }
        g_page.message = match ? "With the match it is too large to send, so the match is taken out now. Send it like this?" : "The report is too large to send. Save the file instead.";
        return;
    }
    if (g_page.idText != g_page.text) {
        g_page.id = NewId();
        g_page.idText = g_page.text;
    }
    g_page.message = "Sending...";
    g_page.sending = FsReportSend::Start(Facts(g_page.report, g_page.description.data(), g_page.id) + packed);
}

void LookAtSending() {
    if (!g_page.sending || !g_page.sending->done) return;
    const auto work = std::exchange(g_page.sending, {});
    g_page.message = work->message;
    if (work->sent) g_page.sentText = g_page.idText;
}

std::optional<ReportText::Run> TakeCrash() {
    std::optional<ReportText::Run> found;
    for (const auto& run : ReportText::Runs(Logs(), ProcessId())) {
        if (!run.crashed || run.offered) continue;
        std::ofstream(run.folder / kOfferedFile) << "";
        std::error_code error;
        // A mistake in Config.toml was explained right then.
        if (!found && !fs::exists(run.folder / "crash_config.txt", error)) found = run;
    }
    return found;
}

int AskOutside(const char* text, const char* yes, const char* no) {
    const std::array<SDL_MessageBoxButtonData, 2> buttons{{{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, yes}, {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, no}}};
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, "Suit Yourself", text, no != nullptr ? 2 : 1, buttons.data(), nullptr};
    int answer = 0;
    return SDL_ShowMessageBox(&box, &answer) ? answer : 0;
}

// The last run never got as far as the game, so this one may not either: windows of the system have to do.
void OfferOutside(const ReportText::Run& crash) {
    if (AskOutside("Suit Yourself stopped last time before the game started.\n\n"
                   "A report of what happened can help to fix it. You can read it first, and it stays on this computer until you send it.",
                   "Make a report", "Not now") != 1)
        return;
    const Report report = Make({"", crash}, false);
    const std::string text = Finish(report, "");
    const fs::path file = Save(text);
    if (file.empty()) return;
    FsMenu::OpenFolder(file);    // opens files too
    if (AskOutside(("The report is open in another window, so that you can read it first. Do you want to send it?\n\n" + Agreement()).c_str(), "Send it", "Don't send") != 1) return;
    const auto work = FsReportSend::Start(Facts(report, "The game stopped before it started.", NewId()) + community::Gzip(text));
    while (!work->done) SDL_Delay(50);
    AskOutside(work->message.c_str(), "Continue", nullptr);
}

} // namespace detail

void AtStart(bool quiet) {
    // The log of a run has to say which version it was.
    RT_LOG(RT_TAG_RUNTIME) << "Suit Yourself build " << detail::kBuild << " (" << detail::kBuildNumber << ")" << std::endl;
    // Nor in tests, where nobody answers.
    for (const char* test : {"FS_TEST_KEYS", "FS_TEST_INPUT", "FS_TEST_STATE", "FS_TEST_JUMP", "FS_TEST_REPLAY"}) quiet = quiet || std::getenv(test) != nullptr;
    if (quiet && std::getenv("FS_TEST_REPORT") == nullptr) return;
    const auto crash = detail::TakeCrash();
    if (!crash) return;
    if (ReportText::GotGoing(detail::Read(crash->folder / "console.log"))) {
        detail::g_crash = crash;
    } else {
        detail::OfferOutside(*crash);
    }
}

void EveryFrame() {
    static unsigned frame = 0;
    if (frame++ % 60 != 0) return;
    detail::Gather();
    FsHostTrace::CrashForTest(false);
    if (!detail::g_crash) return;
    const bool frozen = detail::g_crash->frozen;
    detail::Begin(std::exchange(detail::g_crash, {}));
    detail::g_page.message = frozen ? "The game froze last time. A report can help to fix that." : "The game stopped unexpectedly last time. A report can help to fix that.";
    FsMenu::OpenWindow(kWindowTitle, DrawWindow, kWindowSize);
}

void Open() {
    detail::Begin({});
    FsMenu::OpenWindow(kWindowTitle, DrawWindow, kWindowSize);
}

void DrawWindow() {
    auto& page = detail::g_page;
    if (page.about.empty()) detail::Begin({});
    const float line = ImGui::GetTextLineHeightWithSpacing();
    detail::LookAtSending();
    ImGui::TextWrapped("This collects what helps to find a problem. Nothing leaves this computer until you press Send.");
    ImGui::Spacing();
    if (page.about.size() > 1) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 24.0f);
        if (ImGui::BeginCombo("Which game", page.about[static_cast<std::size_t>(page.chosen)].label.c_str())) {
            for (int i = 0; i < static_cast<int>(page.about.size()); ++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(page.about[static_cast<std::size_t>(i)].label.c_str(), i == page.chosen) && i != page.chosen) {
                    page.chosen = i;
                    detail::Remake();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }
    ImGui::TextWrapped("What happened, and what did you expect? We leave the original game's own bugs as they are, so tell us what is different here. "
                       "Please leave out names, addresses and other personal details.");
    if (ImGui::InputTextMultiline("##what", page.description.data(), page.description.size(), {-1.0f, line * 3.5f})) detail::ShowText();
    if (page.report.hasMatch) {
        if (ImGui::Checkbox("Add the log of the last match, so that it can be played again", &page.withMatch)) detail::Remake();
    }
    ImGui::Text("Everything that is in the report (%d KB):", static_cast<int>(page.text.size() / 1024) + 1);
    const float width = ImGui::GetContentRegionAvail().x;
    const float below = ImGui::CalcTextSize(detail::Agreement().c_str(), nullptr, false, width).y + line * 2.5f + ImGui::GetFrameHeightWithSpacing();
    if (ImGui::BeginChild("report", {0.0f, std::max(ImGui::GetContentRegionAvail().y - below, line * 4.0f)}, ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(page.lines.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const std::size_t from = page.lines[static_cast<std::size_t>(i)];
                const std::size_t to = static_cast<std::size_t>(i) + 1 < page.lines.size() ? page.lines[static_cast<std::size_t>(i) + 1] - 1 : page.text.size();
                // A replay has lines of a hundred thousand letters.
                ImGui::TextUnformatted(page.text.data() + from, page.text.data() + std::min(to, from + 600));
                if (to > from + 600) {
                    ImGui::SameLine(0.0f, 0.0f);
                    ImGui::TextDisabled(" ... (%d more letters in the file)", static_cast<int>(to - from - 600));
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::TextWrapped("%s", detail::Agreement().c_str());
    const bool described = page.description[0] != '\0' || (page.about[static_cast<std::size_t>(page.chosen)].run && page.about[static_cast<std::size_t>(page.chosen)].run->crashed);
    ImGui::BeginDisabled(!described || page.sending || page.sentText == page.text);
    if (ImGui::Button("Send")) detail::StartSending();
    ImGui::EndDisabled();
    if (!described && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Write what happened first.");
    ImGui::SameLine();
    if (ImGui::Button("Only save the file") && detail::SaveOnce()) {
        FsMenu::OpenFolder(page.saved.parent_path());
        page.message = "Saved as " + RuntimeConfigFile::PathToUtf8(page.saved.filename());
    }
    ImGui::SameLine();
    if (ImGui::Button("Privacy policy")) FsPrivacy::OpenPolicy();
    ImGui::TextWrapped("%s", page.message.c_str());
}

} // namespace FsReport
