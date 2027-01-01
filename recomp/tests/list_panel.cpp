// list_panel: our lists with details without the game, with keys and the mouse: Help and about, replays, texture packs. It
// runs the game's own code for the panel (hle/fs_list_panel.cpp) and the lists (hle/fs_own_*.cpp), with stand-ins for the
// game's menus, the browser, downloads and the match log. Built and run by list_panel.sh.
//   list_panel FOLDER     tests, and draws pictures into FOLDER
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>

#include "fs_downloads.h"
#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_list_panel.h"
#include "fs_match_entry.h"
#include "custom_boards.h"
#include "fs_match_log.h"
#include "fs_match_setup.h"
#include "fs_mods.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "fs_own_screens.h"
#include "fs_picture_text.h"
#include "fs_test_state.h"
#include "fs_tournament.h"
#include "memory.h"
#include "runtime_config.h"
#include "fs_privacy.h"
#include "fs_replay.h"
#include "fs_report.h"
#include "fs_update.h"

// ---- what the game has for these ----

namespace {
FsInput::Pointer g_pointer;
bool g_holds = false, g_click = false, g_browser = true, g_daily = true;
int g_wheel = 0, g_language = 0, g_looked = 0;
std::string g_opened, g_copied, g_newer;
const FsGameMenu::Screen g_menu{};
constexpr uint32_t kUp = 8, kDown = 4, kLeft = 1, kRight = 2, kOk = 0x800, kBack = 0x400, kTabAfter = 0x200;
}
extern "C" bool SDL_OpenURL(const char* page) { return g_browser && (g_opened = page, true); }
namespace FsGameMenu {
void Refresh() {}
std::string Words(const char* english, const char* french, const char* spanish) { return g_language == 0 ? english : g_language == 1 ? french : spanish; }
} // namespace FsGameMenu
namespace FsOwnScreens {
const FsGameMenu::Screen& OwnMenu() { return g_menu; }
const FsGameMenu::Screen& Picture() { return g_menu; }
} // namespace FsOwnScreens
namespace FsInput {
Pointer GetPointer() { return g_pointer; }
bool ClickStillDown() { return g_holds; }
bool TakeClick() { return std::exchange(g_click, false); }
int TakeWheel() { return std::exchange(g_wheel, 0); }
void CopyText(const std::string& text) { g_copied = text; }
} // namespace FsInput
namespace {
bool g_recording = false;
std::vector<Replay::Match> g_matches;
std::string g_played, g_pack;
std::map<std::string, int> g_installed;
community::Status g_status;    // of every pack that isn't there
}
namespace MatchLog {
bool IsOn() { return g_recording; }
void SetOn(bool on) { g_recording = on; }
} // namespace MatchLog
namespace Replay {
std::vector<Match> Matches() { return g_matches; }
bool PlayNext(const std::string& path, bool) { g_played = path; return true; }
} // namespace Replay
namespace FsMatchEntry { void Request() { g_played += " now"; } }
namespace community {
Packs::Packs(std::filesystem::path, std::filesystem::path, Fetch) {}
Packs::~Packs() = default;
void Packs::download(const Pack&) { g_status.step = Status::Step::Downloading; g_status.bytes = 48'300'000; }
void Packs::cancel(const std::string&) { g_status = {}; }
Status Packs::status(const std::string& id) const { return g_installed.contains(id) || id == "hq" ? Status{} : g_status; }
std::string Packs::remove(const std::string& id) { g_installed.erase(id); return {}; }
std::map<std::string, int> Packs::installed() const { return g_installed; }
const std::vector<Pack>& packs() {
    static const std::vector<Pack> all{{"faithful-uhd", "Faithful UHD Fortune Street", "ItsPancho8", "The menus, letters, characters, dice and minigames in higher resolution, close to the original.", "CC BY-NC-ND 4.0", "", 691121},
                                       {"hq", "Fortune Street HQ Texture Pack", "Fixed Fun and the Custom Street community",
                                        "The pack from the community site, with many pictures drawn anew. It also covers Custom Street World Tour.", "", "", 0}};
    return all;
}
} // namespace community
namespace FsDownloads {
community::Packs& TexturePacks() { static community::Packs packs{{}, {}, {}}; return packs; }
std::string CurrentPack() { return g_pack; }
void UsePack(const std::string& id) { g_pack = id; }
void DrawTextures() {}
} // namespace FsDownloads
namespace {
std::vector<FsMiis::Own> g_miis{{3, "Synack"}, {5, "Ann"}};
}
// The game's memory, which has nothing: its language is English then.
namespace MemoryInline {
uintptr_t g_fullReadablePageBias[kPageCount];
uint32_t Read32Slow(uint32_t) { return 0; }
} // namespace MemoryInline
namespace FsGameMenu {
// Only what opening and choosing do counts here.
void Open(const Screen& screen) { g_opened = screen.heading ? screen.heading() : screen.title(); }
void Back() { g_opened = "back"; }
void Leave(uint32_t, bool) { g_opened = "match"; }
void Say(std::string, std::function<void()> then) { if (then) then(); }
Button Choice(std::string label, std::string, std::vector<std::string>, int, std::function<void(int)> pick) { return {label, "", [pick] { pick(0); }}; }
Button Switch(std::string label, std::string, bool, std::function<void(bool)>) { return {label, "", {}}; }
Button Amount(std::string label, std::string, std::string, std::function<void(int)>, std::function<void()>) { return {label, "", {}}; }
Button Link(std::string label, std::string, std::string, std::function<void()> chosen) { return {label, "", chosen}; }
} // namespace FsGameMenu
namespace matchsetup {
// A file here is only the target, which is enough to tell presets apart.
const std::vector<std::string>& boardNames() {
    static const std::vector<std::string> names{"Castle Trodain", "Alefgard", "Delfino Plaza"};
    return names;
}
ReadResult read(const std::string& text) {
    if (text.empty()) return {std::nullopt, "line 3 has a setting that this version doesn't know"};
    Setup setup;
    setup.target = std::stoi(text);
    setup.notes = "Round one. The first two of each table go on.";
    return {setup, ""};
}
std::string check(const Setup&) { return {}; }
std::string write(const Setup& setup) { return std::to_string(setup.target); }
bool isPlainName(const std::string&) { return true; }
} // namespace matchsetup
namespace boardfile {
SettingsResult readSettings(const std::string&) { return {}; }
const std::string& textFor(const LocalizedText&, const std::string&) { static const std::string name = "Mine"; return name; }
} // namespace boardfile
namespace { std::string g_cantUse; std::vector<std::string> g_fileMods; }
namespace FsMatchSetup {
std::string Use(const matchsetup::Setup&, From) { return g_cantUse; }
matchsetup::Setup Fresh(matchsetup::Rules, int) { return {}; }
int UsualTarget(matchsetup::Rules, int board) { return 10000 + board; }
int UsualCash(matchsetup::Rules, int) { return 1500; }
matchsetup::CustomBoard Whole(boardfile::BoardSettings, const std::vector<boardfile::Board>&) { return {}; }
std::string BoardName(const matchsetup::Setup& setup) { return matchsetup::boardNames()[static_cast<size_t>(setup.board)]; }
} // namespace FsMatchSetup
namespace CustomBoards { std::vector<Listed> List() { return {}; } }
namespace FsMods {
const std::vector<Script>& Scripts() { static const std::vector<Script> none; return none; }
const std::vector<std::string>& FileMods() { return g_fileMods; }
} // namespace FsMods
namespace FsMiis {
std::vector<Own> List() { return g_miis; }
bool Usable() { return true; }
bool HasDolphin() { return true; }
void AddFromDolphin() {}
void AddFromFile() { g_opened = "file"; }
void Change(int slot) { g_opened = "mii " + std::to_string(slot); }
bool Remove(int slot) { std::erase_if(g_miis, [slot](const Own& mii) { return mii.slot == slot; }); return slot != 0; }
void DrawSettings() {}
} // namespace FsMiis
namespace FsMiiMaker { void Open(std::optional<mii::Mii>) { g_opened = "new mii"; } }
namespace FsPrivacy { bool Accepted() { return true; } }
namespace FsReport { void Open() { g_opened = "report"; } }
namespace FsUpdate {
std::string Newer() { return g_newer; }
std::string Current() { return "0.3.0"; }
std::string Newest() { return g_newer.empty() ? "0.3.0" : g_newer; }
std::string Problem() { return {}; }
std::string Page() { return "download"; }
bool OpenPage() { g_opened = Page(); return true; }
bool IsTestBuild() { return false; }
bool IsOn() { return g_daily; }
void SetOn(bool on) { g_daily = on; }
bool Looking() { return false; }
void LookNow() { ++g_looked; }
} // namespace FsUpdate
namespace FsTestState { void Note(const std::string&, float, float) {} }
namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept {
    left = top = 0;
    width = height = 1;
    return true;
}
} // namespace aurora::window

// ---- the test ----

namespace {
#undef CHECK
#define CHECK(what) do { if (!(what)) throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #what); } while (false)

const FsGameMenu::Screen* g_screen = nullptr;
uint32_t g_reached = 0;    // the buttons that got through to the game in the last frame
void Frame(uint32_t held = 0) {
    uint32_t hold = held, other = 0;
    FsListPanel::TakeButtons(hold, other);
    g_reached = hold | other;
    g_screen->each();
}
void Press(uint32_t button, int times = 1) { while (times-- > 0) Frame(button), Frame(); }
void Mouse(float x, float y, bool click) {
    g_pointer = {x / FsPictureText::Picture()->halfWidth, y / 240 - 1, true, true, true};
    g_click = click;
    Frame();
    g_pointer = {};
    g_click = false;
    Frame();
}
void Show(const FsGameMenu::Screen& screen) {
    for (int i = 0; i < 6; ++i) { uint32_t none = 0, other = 0; FsListPanel::TakeButtons(none, other); }
    g_screen = &screen;
    Frame();
}

// A list with everything: switches, more than one action, and questions.
std::vector<std::string> g_names;
bool g_on = false;
int g_watched = 0;
const FsListPanel::List g_test{
    .entries = [](int) {
        std::vector<FsListPanel::Entry> all{{.key = "switch", .name = "A switch", .state = g_on ? FsListPanel::Switch::On : FsListPanel::Switch::Off, .actions = {{"", [] { g_on = !g_on; }}}}};
        for (const std::string& name : g_names)
            all.push_back({.key = name, .name = name, .texts = {{"", std::string(900, 'x')}},
                           .actions = {{"Watch", [] { ++g_watched; }}, {"Delete", [name] { std::erase(g_names, name); }, "Really delete it?"}}});
        return all;
    },
    .below = [] { return std::vector<FsListPanel::Action>{{"Clear", [] { g_names.clear(); }, "Really clear all?"}}; }};

void TestPanel() {
    Show(FsOwnScreens::About());
    Press(kTabAfter); Press(kDown, 2); Press(kOk);
    CHECK(g_opened == "https://github.com/FortuneStreetModding/fortune-avenue-qt");
    g_opened.clear();
    g_browser = false;
    Press(kDown); Press(kOk);
    CHECK(g_opened.empty() && g_copied == "https://github.com/BoIitos/FortuneStreetFixes");
    g_browser = true;
    Press(kDown, 3);    // stops at the end
    CHECK(FsListPanel::Selected() == "https://github.com/BoIitos/FortuneStreetFixes");
    Press(kRight, 2);
    CHECK(FsListPanel::Tab() == 3);
    Press(kDown, 17); Press(kOk);
    CHECK(g_opened == "https://github.com/AppImage/type2-runtime");
    g_holds = true;    // the bar, from its end to its start and on to the middle
    Mouse(58, 200, true);
    Mouse(0, 170, false); Press(kUp, 20);
    CHECK(FsListPanel::Selected() == "https://github.com/patchzyy/Wiicompiled");
    Mouse(58, 340, true); CHECK(FsListPanel::Selected() != "https://github.com/patchzyy/Wiicompiled");    // out of view, so another one is
    g_holds = false; Frame();
    Press(kRight);      // round to the first
    CHECK(FsListPanel::Tab() == 0 && FsListPanel::Selected() == "version");
    Press(kOk); Press(kOk);
    CHECK(g_looked == 1);
    Press(kRight); Press(kOk);    // the button beside it
    CHECK(!g_daily);
    g_newer = "0.3.1"; Frame(); Press(kUp); Press(kOk); CHECK(g_opened == "download");
    g_newer.clear(); Frame();
    Press(kLeft); Press(kDown, 2); Press(kOk);    // who made this has nothing to press
    CHECK(FsListPanel::Selected() == "who");
    Frame(kBack); CHECK(g_reached == kBack);
    Frame(kOk); CHECK(g_reached == 0);

    static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(g_test, {});
    g_names = {"One", "Two", "Three"};
    Show(screen);
    Press(kOk); CHECK(g_on);
    Press(kDown, 2); Press(kOk); CHECK(g_watched == 0);
    Press(kOk); CHECK(g_watched == 1);
    Press(kDown); Press(kOk); CHECK(g_names.size() == 3);
    Press(kUp); Press(kDown); Press(kOk); CHECK(g_names.size() == 3);    // moving away took the first press back
    Press(kOk); CHECK(g_names == (std::vector<std::string>{"One", "Three"}));
    Press(kOk); CHECK(g_watched == 1);    // on the next line, but not on its buttons
    Press(kLeft);
    g_names.insert(g_names.begin(), "New"); Frame(); CHECK(FsListPanel::Selected() == "Three");
    Mouse(-100, 166, false); CHECK(FsListPanel::Selected() == "Three");    // the way to the buttons leads over lines
    Mouse(-100, 166, true); CHECK(FsListPanel::Selected() == "New");
    Press(kDown, 3); Press(kOk); Press(kOk); CHECK(g_names.empty());
    Show(FsOwnScreens::About());
    CHECK(FsListPanel::Tab() == 0 && FsListPanel::Selected() == "who");    // where the player was
}

void TestPacks() {
    Show(FsOwnScreens::TexturePacks());
    Press(kOk);    // the original graphics are in use
    Press(kDown); Press(kOk);
    CHECK(g_status.busy());
    Press(kOk); CHECK(!g_status.busy());
    g_installed["faithful-uhd"] = 900; Frame();
    Press(kOk); Press(kOk); CHECK(g_pack == "faithful-uhd");
    Press(kDown); Press(kOk); CHECK(!g_installed.empty());
    Press(kOk); CHECK(g_installed.empty() && g_pack.empty());
}

void TestMiis() {
    Show(FsOwnScreens::Miis());
    Press(kOk); Press(kOk); CHECK(g_opened == "mii 3");
    Press(kDown); Press(kOk); Press(kOk); CHECK(g_miis.size() == 1 && g_miis[0].slot == 5);
    Press(kDown, 2); Press(kOk); CHECK(g_opened == "new mii");
    Press(kRight); Press(kOk); CHECK(g_opened == "file");
    Press(kUp, 3);
}

void TestTournament() {
    const std::filesystem::path folder = RuntimeConfigFile::ResolveConfigPath().parent_path() / "tournaments";
    CHECK(folder.string().starts_with(std::getenv("XDG_DATA_HOME")));
    const auto there = [&](const char* name) { return std::filesystem::exists(folder / name); };
    std::filesystem::remove_all(folder);
    Show(FsTournament::List());
    Press(kDown); Press(kOk);
    CHECK(g_opened == "New tournament preset");
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "Spring cup.yaml") << 20000;
    std::ofstream(folder / "Broken.yaml");
    std::ofstream(folder / "Friday.yaml") << 12000;
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));    // as if the player had been elsewhere
    Show(FsTournament::List());
    Press(kUp, 3); CHECK(FsListPanel::Selected() == "Broken");
    Press(kOk); CHECK(there("Broken.yaml"));    // only goes to the button
    Press(kOk); CHECK(there("Broken.yaml"));
    Press(kOk); CHECK(!there("Broken.yaml") && there("Friday.yaml") && there("Spring cup.yaml"));
    CHECK(FsListPanel::Selected() == "Friday");
    Press(kDown); Press(kOk); Press(kOk); CHECK(g_opened == "match");
    g_cantUse = "no such board"; g_opened.clear(); Press(kOk); CHECK(g_opened.empty());
    g_cantUse.clear(); g_fileMods = {"x"}; Frame();
    Press(kOk); CHECK(g_opened.empty());
    Press(kOk); CHECK(g_opened == "match");
    g_fileMods.clear(); Frame();
    Press(kDown); Press(kOk); CHECK(g_opened == "Spring cup");    // the editor, with its name as the heading
}

// Many buttons, of which the short ones stand beside each other.
void TestHalves() {
    static std::string pressed;
    static const FsListPanel::List keys{.entries = [](int) {
        FsListPanel::Entry line{.key = "ok", .name = "OK, roll the die", .mark = "Return, Space, Z, Keypad Enter, Mouse Left, Pad A", .under = "Return, Space, Z, Keypad Enter, Mouse Left, Pad A",
                                .texts = {{"", "Choose one of these to remove it."}}, .actions = {{"Add a key or button", [] { pressed = "add"; }}}};
        for (const char* key : {"Return", "Space", "Z", "Keypad Enter", "Mouse Left"}) line.actions.push_back({key, [key] { pressed = key; }, "", true});
        return std::vector<FsListPanel::Entry>{line, {.key = "back", .name = "Back"}};
    }};
    static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(keys, {});
    Show(screen);
    Press(kOk); Press(kDown); Press(kRight); Press(kOk); CHECK(pressed == "Space");
    Press(kDown); Press(kOk); CHECK(pressed == "Keypad Enter");
    Press(kDown); Press(kOk); CHECK(pressed == "Mouse Left");
    Press(kUp, 2); Press(kOk); CHECK(pressed == "Return");
    Press(kUp); Press(kOk); CHECK(pressed == "add");
    Press(kRight); Press(kOk); CHECK(pressed == "add");
}

void TestReplays(const std::filesystem::path& folder) {
    const std::time_t now = std::time(nullptr);
    const char* boards[] = {"Castle Trodain", "Alefgard", "Delfino Plaza", "Yoshi's Island", "Peach Castle", "Mario Circuit", "Slimenia", "Starship Mario"};
    const auto path = [&](int i) { return (folder / ("log" + std::to_string(i) + ".jsonl")).string(); };
    for (int i = 0; i < 8; ++i) {
        std::ofstream(path(i)) << R"({"event":"start","time":)" << now - i * 50000 << R"(,"board_name":")" << boards[i] << R"(","rules":"standard","target":18000,"players":["Synack","Slime","Yoshi","Platypunk"]})" "\n"
                                  R"({"event":"turn","turn":42,"player":1})" "\n"
                                  R"({"event":"end","standings":[{"net_worth":12980},{"net_worth":18450},{"net_worth":9120},{"net_worth":400}]})" "\n";
        g_matches.push_back({path(i), boards[i]});
    }
    g_matches.push_back({path(99), "2026-12-01 a log that is gone"});
    Show(FsOwnScreens::Replays());
    Press(kDown, 2); Press(kOk);
    CHECK(g_played == path(2) + " now");
    Press(kDown, 7); Press(kOk);
    CHECK(g_recording);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path folder = std::filesystem::absolute(argv[1]);
    setenv("XDG_DATA_HOME", (folder / "data").c_str(), 1);    // presets are files beside the settings, and the player's own stay alone
    try {
        Runner runner(1920, 1080, 1.0f);
        TestPanel();
        TestPacks();
        TestMiis();
        TestReplays(folder);
        TestTournament();
        TestHalves();
                std::printf("keys and the mouse: passed\n");

        // Pictures, on black and on white so that they can be laid over one of the game.
        ImU32 under = 0;
        runner.under = [&] {
            ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, under);
            FsListPanel::Draw();
        };
        const auto draw = [&](const std::string& name) {
            FsListPanel::BetweenFrames();
            runner.takeFonts();
            for (const auto& [kind, color] : {std::pair{"-black.ppm", IM_COL32(0, 0, 0, 255)}, {"-white.ppm", IM_COL32(255, 255, 255, 255)}}) {
                under = color;
                runner.frame(1);
                CHECK(runner.shot((folder / (name + kind)).string()));
            }
        };
        draw("halves");
        g_opened.clear();
        for (int language = 0; language < 3; ++language) {
            g_language = language;
            const std::string end = language == 0 ? "" : language == 1 ? "-fr" : "-es";
            Show(FsOwnScreens::About());
            while (FsListPanel::Tab() != 0) Press(kTabAfter);
            Press(kUp, 4); draw("version" + end);
            g_newer = "0.3.1"; Frame(); Press(kOk, 2); draw("newer" + end); Press(kLeft); g_newer.clear(); g_opened.clear(); Frame();
            Press(kDown, 2); draw("who" + end);
            Press(kDown); draw("license" + end);
            Press(kTabAfter); draw("community" + end);
            Press(kTabAfter); Press(kDown, 2); draw("downloads" + end);
            Press(kTabAfter); draw("projects" + end);
            Show(FsOwnScreens::Replays()); Press(kUp, 12); draw("replays" + end);
            g_installed["faithful-uhd"] = 900;
            Show(FsOwnScreens::TexturePacks()); Press(kUp, 4); Press(kDown); Press(kOk); draw("packs" + end);
            Press(kLeft); Press(kDown); draw("packs-by-hand" + end);
            g_miis = {{3, "Synack"}, {5, "Ann"}};
            Show(FsOwnScreens::Miis()); Press(kUp, 4); Press(kOk); draw("miis" + end);
            Show(FsTournament::List()); Press(kUp, 4); Press(kDown); Press(kOk); draw("tournament" + end);
        }
        std::printf("pictures: %s\n", folder.string().c_str());
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        return 1;
    }
    return 0;
}
