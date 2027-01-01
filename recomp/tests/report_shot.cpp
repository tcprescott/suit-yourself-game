// report_shot: problem reports without the game, a window or a graphics card. It makes a folder of logs with names in
// them, runs the game's own code (fs_report.cpp) on it, checks what gets into the file, and saves pictures.
//
// Built by report_shot.sh.   report_shot DATA PICTURES
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <SDL3/SDL_messagebox.h>

namespace {
std::vector<std::string> g_opened, g_asked;
bool Ask(const SDL_MessageBoxData* box, int* answer) { return g_asked.emplace_back(box->message), *answer = 1, true; }
} // namespace
#define SDL_ShowMessageBox Ask
#include "../runtime/src/fs_report.cpp"
#include "../runtime/src/fs_report_send.cpp"

#include <memory>
#include <random>

namespace FsMenu {
void OpenFolder(const std::filesystem::path& folder) { g_opened.push_back(folder.string()); }
} // namespace FsMenu
// What the game has for these.
namespace FsHostTrace {
void CrashForTest(bool) {}
} // namespace FsHostTrace
namespace FsPrivacy {
void OpenPolicy() {}
} // namespace FsPrivacy
namespace FsMods {
std::vector<Mod> Loaded() { return {{"double-salary", "1f2e3d", true}, {"Annabel's rules", "aabb", false}}; }
const std::vector<std::string>& FileMods() { static const std::vector<std::string> none; return none; }
} // namespace FsMods
namespace FsDownloads {
std::string CurrentPack() { return "faithful-uhd"; }
std::string CurlProgram() { return "curl"; }
} // namespace FsDownloads
namespace OnlineRoom {
std::string Name() { return "Annabel"; }
std::string Code() { return "QKXZW"; }
const std::array<std::string, netplay::kMaxPlayers>& Players() { static const std::array<std::string, netplay::kMaxPlayers> all{"Annabel", "Benedikt"}; return all; }
} // namespace OnlineRoom
namespace OnlineWatch {
std::vector<std::string> Names() { return {"Hildegard"}; }
std::vector<Watcher> Asking() { return {{1, "Irmgard"}}; }
std::string OwnCode() { return "PPRST"; }
} // namespace OnlineWatch
namespace FsParty {
bool On() { return true; }
Room Look() { Room room; room.code = "WWPHN"; room.places[0] = {true, false, "Ceci"}; return room; }
} // namespace FsParty
namespace FsSeats { Plays Who(int seat) { return seat == 0 ? Plays::Person : seat == 1 ? Plays::Computer : Plays::Nobody; } }
namespace MatchLog {
std::string PlayerName(int player) { return player == 0 ? "Dorothea" : "Luigi"; }
std::filesystem::path Folder() { return RuntimeConfigFile::ApplicationDataDirectory() / "match-logs"; }
} // namespace MatchLog
namespace FsMiis { std::vector<Own> List() { return {{0, "Edeltraud"}}; } }

namespace {
void check(bool ok, const std::string& what) {
    if (!ok) std::printf("FAILED: %s\n", what.c_str()), ++failures;
}
void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
std::string all(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::string newestReport() {
    std::filesystem::path newest;
    for (const auto& file : std::filesystem::directory_iterator(RuntimeConfigFile::ApplicationDataDirectory() / "reports"))
        if (newest.empty() || file.last_write_time() > std::filesystem::last_write_time(newest)) newest = file.path();
    return newest.empty() ? "" : all(newest);
}
void nothingPrivate(const std::string& text, const char* which) {
    for (const char* word : {"Annabel", "Benedikt", "Ceci", "Dorothea", "Edeltraud", "Friederike", "QKXZW", "WWPHN", "OLDRM", "zaphod", "0044006f0072", "10.20.30.40", "MEMORY", "Gertrude", "Hildegard", "Irmgard", "PPRST"})
        check(text.find(word) == std::string::npos, std::string(which) + " has " + word);
}
} // namespace

int main(int, char** argv) {
    const std::filesystem::path data = RuntimeConfigFile::ApplicationDataDirectory();
    const std::string pictures = argv[2], pid = std::to_string(FsReport::detail::ProcessId());
    const std::string log =
        "[runtime-config] /srv/zaphod/Config.toml loaded dvd_root=/home/zaphod/disc\n[runtime] read ~/Gertrude and me/boards/x.yaml\n[aurora] [1] [aurora::system_info] CPU model: Test CPU\n"
        "[aurora] [1] [aurora::system_info] OS: Test OS 1\n  Device: Test Card 9000 (DiscreteGPU)\n[runtime] graphics backend: vulkan\n"
        "[gx] GX worker started\n[runtime] Party mode: room WWPHN\n[runtime] Online: on screen: Benedikt left.\n[runtime] Online: on screen: Irmgard wants to watch, like Hildegard, with PPRST\n[net] 10.20.30.40 refused\n"
        "[runtime] Match log: ~/match-logs/2026-12-31 08-00-00 Castle.txt\n";
    write(data / "Config.toml", "[online]\nname = \"Annabel\"\n[video]\nvsync = false\n");
    write(data / "Logs" / ("base_300_pid" + pid) / "console.log", log);
    const auto crash = data / "Logs" / "base_200_pid1";
    write(crash / "console.log", log + "[runtime] Online: on screen: Friederike left room OLDRM\n");
    write(crash / "private-words.txt", "# x\nname Friederike\ncode OLDRM\n");
    write(crash / "crash_summary.json", R"({"details":"addr=0x0, Friederike"})");
    write(crash / "crash_exception.txt", "PC=0x80001234\n");
    write(crash / "crash_memory.txt", "MEMORY");
    write(crash / "mem1.bin", "MEMORY");
    write(data / "match-logs/2026-12-31 08-00-00 Castle.txt", "Turn 1: Dorothea\n  Dorothea rolls 4\n");
    write(data / "match-logs/2026-12-31 08-00-00 Castle.jsonl",
          R"({"event":"start","settings":"ffff0044006f0072006f00740068006500610000","players":["Dorothea","Luigi","Yoshi","Peach"]})" "\n" R"({"event":"roll","value":4})" "\n");

    // After a crash while the game ran, the window opens by itself, once.
    FsReport::AtStart(false);
    check(g_asked.empty(), "asked outside");
    check(FsReport::detail::g_crash.has_value(), "the crash was not found");
    Runner runner(900, 720, 1.0f);
    const auto wait = [&runner] { for (int i = 0; i < 4; ++i) runner.step("wait:1"); };
    FsReport::EveryFrame();
    wait();
    check(FsMenu::Active(), "the window did not open");
    runner.step("shot:" + pictures + "/after-a-crash.ppm");
    auto& page = FsReport::detail::g_page;
    check(page.about.size() == 2 && page.chosen == 1, "the crash is not chosen");
    check(FsReport::detail::SaveOnce(), "not saved");
    const std::string first = newestReport();
    nothingPrivate(first, "the report on the crash");
    for (const char* wanted : {"PC=0x80001234", "Test Card 9000", "Player 1 rolls 4", "One that crashed", "double-salary", "vsync = false", "Player 1\",\"Luigi"})
        check(first.find(wanted) != std::string::npos, std::string("the report lacks ") + wanted);
    check(first == page.text, "the file is not what the window showed");
    FsReport::detail::g_crash.reset();
    FsReport::AtStart(false);
    check(!FsReport::detail::g_crash && g_asked.empty(), "offered twice");

    // From the menu.
    FsReport::Open();
    std::snprintf(page.description.data(), page.description.size(), "The board turned upside down & the shop #3 was gone.");
    FsReport::detail::ShowText();
    wait();
    runner.step("shot:" + pictures + "/from-the-menu.ppm");
    nothingPrivate(page.text, "the report on this run");
    check(page.text.find("upside down") != std::string::npos && page.text.find("One that crashed") == std::string::npos, "the wrong run");
    // Sending it. report_shot.sh has a stand-in for the inbox, which writes what arrives to a file.
    const auto send = [&page, &wait] {
        FsReport::detail::StartSending();
        for (int i = 0; i < 200 && page.sending; ++i) SDL_Delay(20), wait();
    };
    const auto arrived = [] { return all("arrived"); };
    send();
    check(page.message.find("Sent. Thank you! It is report K7M2QX") == 0 && page.sentText == page.text, "not sent: " + page.message);
    const std::string body = arrived(), facts = body.substr(0, body.find('\n'));
    check(facts.find(R"("what":"The board turned upside down & the shop #3 was gone.")") != std::string::npos && facts.find("Test Card 9000") != std::string::npos, "the facts: " + facts);
    nothingPrivate(facts, "what may become public");
    check(all("unpacked") == page.text, "what arrived is not what the window showed");
    runner.step("shot:" + pictures + "/sent.ppm");
    const std::string id = facts.substr(0, 45);
    page.sentText.clear();
    send();
    check(arrived().substr(0, 45) == id, "a second try is a second report");
    std::snprintf(page.description.data(), page.description.size(), "full");
    FsReport::detail::ShowText();
    send();
    check(page.message.find("The inbox for reports is full") == 0 && page.sentText != page.text, "full: " + page.message);
    check(arrived().substr(0, 45) != id, "another report has the same id");
    // When only the web server in front of the inbox is there, it answers with a page of its own.
    std::snprintf(page.description.data(), page.description.size(), "closed");
    FsReport::detail::ShowText();
    send();
    check(page.message.find("The inbox for reports isn't open") == 0 && page.sentText != page.text, "closed: " + page.message);
    // More than the inbox takes: the match goes, and the player looks again.
    std::mt19937 random(1);
    std::string noise;
    while (noise.size() < 4'000'000) noise += static_cast<char>('0' + random() % 64);
    page.report.sections.push_back({"Match", noise});
    page.report.hasMatch = page.withMatch = true;
    FsReport::detail::ShowText();
    FsReport::detail::StartSending();
    check(!page.sending && !page.withMatch && page.message.find("the match is taken out") != std::string::npos && page.text.size() < 1'000'000, "too large");
    check(!std::filesystem::exists(data / "report-to-send.tmp"), "the packed report was left behind");

    // A run that never got to the game: windows of the system.
    write(data / "Logs/base_250_pid2/console.log", "[aurora] no graphics card for zaphod\n");
    write(data / "Logs/base_250_pid2/crash_summary.json", "{}");
    g_opened.clear();
    FsReport::AtStart(true);
    check(g_asked.empty(), "asked in a quiet run");
    FsReport::AtStart(false);
    check(g_asked.size() == 3 && g_asked[2].find("Sent.") == 0 && g_opened.size() == 1 && !FsReport::detail::g_crash, "not offered outside");
    nothingPrivate(newestReport(), "the report from outside");

    // A game that froze until somebody closed it.
    write(data / "Logs/base_260_pid3/console.log", log);
    write(data / "Logs/base_260_pid3/crash_freeze.txt", "[runtime] the game froze: nothing in the program answers, Friederike\n");
    FsReport::AtStart(false);
    check(FsReport::detail::g_crash && FsReport::detail::g_crash->frozen, "the freeze was not found");
    do FsReport::EveryFrame(); while (FsReport::detail::g_crash);
    wait();
    runner.step("shot:" + pictures + "/after-a-freeze.ppm");
    check(page.message.find("froze last time") != std::string::npos && page.text.find("One that froze") != std::string::npos &&
          page.text.find("nothing in the program answers") != std::string::npos, "the report on the freeze");
    std::printf(failures ? "%d checks failed\n" : "all passed\n", failures);
    return failures != 0;
}
