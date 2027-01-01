// board_browser: "Find a board" without the game, with keys, a controller's buttons and the mouse. It runs the game's own
// code for it (hle/fs_board_browser.cpp, fs_letters.cpp, fs_panel_art.cpp) and libs/community against a small site made
// here, with a stand-in for the game's menus and its list of boards. Built and run by board_browser.sh.
//   board_browser FOLDER     tests, and draws pictures into FOLDER
//   board_browser FOLDER --look    only draws, with the site that curl reaches (see community_shot.sh)
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

#include "boardfile/io.h"
#include "community/boards.h"
#include "custom_boards.h"
#include "fs_board_browser.h"
#include "fs_downloads.h"
#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_own_screens.h"
#include "fs_picture_text.h"

namespace fs = std::filesystem;

// ---- what the game has for these ----

namespace {
const FsGameMenu::Screen* g_shown = nullptr;
uint32_t g_left = 0, g_playNext = 0;
FsInput::Pointer g_pointer;
FsInput::Device g_device = FsInput::Device::Keyboard;
bool g_click = false;
int g_wheel = 0;
std::string g_typed;
fs::path g_folder;
std::optional<community::Boards> g_boards;
unsigned g_version = 0;
std::atomic<int> g_boardFiles{0};
const FsGameMenu::Screen g_menu{};

constexpr uint32_t kUp = 8, kDown = 4, kLeft = 1, kRight = 2, kOk = 0x800, kBack = 0x400, kFind = 0x100, kPageDown = 0x200;
}
namespace FsGameMenu {
void Open(const Screen& screen) { g_shown = &screen; }
void Leave(uint32_t scene, bool) { g_left = scene; g_shown = &g_menu; }
void Refresh() {}
std::string Words(const char* english, const char*, const char*) { return english; }
} // namespace FsGameMenu
namespace FsOwnScreens { const FsGameMenu::Screen& Boards() { return g_menu; } }
namespace FsInput {
Pointer GetPointer() { return g_pointer; }
bool TakeClick() { return std::exchange(g_click, false); }
void SetOver(Over) {}
int TakeWheel() { return std::exchange(g_wheel, 0); }
std::string TakeText(bool) { return std::exchange(g_typed, {}); }
Device LastDevice() { return g_device; }
Hint HintFor(uint32_t) { return {0, "Q", "Q", "LB"}; }
} // namespace FsInput
namespace FsDownloads {
community::Boards& CommunityBoards() { return *g_boards; }
unsigned BoardsVersion() { return g_version; }
} // namespace FsDownloads
namespace CustomBoards {    // the numbers follow the names of the folders
std::vector<fs::path> Folders() {
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator it(g_folder / "boards", error), end; !error && it != end; it.increment(error)) if (it->is_directory()) folders.push_back(it->path());
    std::ranges::sort(folders);
    return folders;
}
void Rescan() {}
std::string Problem(const fs::path&) { return {}; }
uint32_t MapIn(const fs::path& folder) {
    const auto folders = Folders();
    const auto at = std::ranges::find(folders, folder);
    return at == folders.end() ? 0 : 124 + static_cast<uint32_t>(at - folders.begin());
}
std::optional<Listed> Look(uint32_t) { return std::nullopt; }
void ChooseNext(uint32_t map) { g_playNext = map; }
} // namespace CustomBoards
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

uint32_t g_reached = 0;     // the buttons that got through to the game in the last frame
bool g_gameList = false;    // the game's own list is open
uint32_t g_chosen = 0;      // what was chosen for it

void Frame(uint32_t held = 0) {
    if (g_boards->takeChanged()) ++g_version;
    uint32_t hold = held, other = 0;
    FsBoardBrowser::TakeButtons(hold, other);
    g_reached = hold | other;
    if (g_gameList) {
        if (const uint32_t map = FsBoardBrowser::AtGameList(false, [] { return std::vector<FsBoardBrowser::Listed>{{9, "Castle Trodain"}, {10, "Ghost Ship"}}; }); map != 0) g_chosen = map;
    }
    if (g_shown->each) g_shown->each();
    if ((g_reached & kBack) != 0) g_shown = &g_menu;
}
void Frames(int n) { while (n-- > 0) Frame(); }
void Press(uint32_t button) { Frame(button); Frame(); }
void Type(const std::string& text) { g_typed = text; Frame(); }
std::string Help() { return g_shown->buttons ? g_shown->buttons()[0].help : ""; }
template <class Until> bool Wait(Until until) {
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20); std::chrono::steady_clock::now() < end;) {
        Frame();
        if (until()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
void Click(float x, float y) {
    g_device = FsInput::Device::Mouse;
    g_pointer = {x / FsPictureText::Picture()->halfWidth, y / 240 - 1, true, true, true};
    g_click = true;
    Frame();
    g_pointer = {};
    Frame();
    g_device = FsInput::Device::Keyboard;
}
// There, and the download has ended: until then the button still says Stop.
bool Have(const std::string& slug) { return g_boards->installed().contains(slug) && !g_boards->status(slug).busy(); }

// 40 boards: "board-N" is "Board N", every fourth one has the Easy Rules, and the one with the highest number is the newest.
std::string Catalog() {
    std::string list = "[";
    for (int i = 0; i < 40; ++i) {
        const std::string n = std::to_string(i);
        list += std::string(i == 0 ? "" : ",") + R"({"slug":"board-)" + n + R"(","nameEn":")" + (i == 7 ? "Sky Harbour" : "Board " + n) + R"(","descEn":"A test.","ruleSet":")" + (i % 4 == 0 ? "Easy" : "Standard") +
                R"(","background":"bg101","authors":[{"name":")" + (i == 9 ? "Marco" : "Dana") + R"("}],"frbFiles":["b"],"currentVersion":1,"uploadDate":)" + std::to_string(1000 + i) + R"(,"lastUpdated":)" + std::to_string(5000 - i) + "}";
    }
    return list + "]";
}

void AsScreen(const std::function<void(const std::string&)>& draw) {
    FsBoardBrowser::Open(false);
    CHECK(Wait([] { return Help() == "40 boards by the Custom Street community."; }));
    Frames(30);
    draw("list");
    CHECK(Wait([] { return g_boardFiles == 1; }));    // for the picture of the first one
    // Holding down moves on by itself, but asks the site for nothing on the way.
    for (int i = 0; i < 60; ++i) Frame(kDown);
    Frame();
    draw("list");
    CHECK(g_boardFiles == 1);
    Frames(30);
    draw("list");
    CHECK(Wait([] { return g_boardFiles == 2; }));

    // By name and by maker, while typing. Upper case doesn't matter, and Backspace takes a letter back.
    Type("sky x");
    CHECK(Help() == "0 of 40 boards.");
    Type("\b\b");
    CHECK(Help() == "1 of 40 boards.");
    draw("search");
    Press(kOk);
    Press(kOk);    // Download
    CHECK(Wait([] { return Have("board-7"); }));
    CHECK(g_boards->installed().size() == 1);
    Frames(3);
    Press(kOk);    // Play
    CHECK(g_left == FsGameMenu::kFreePlay && g_playNext == 124);
    Frames(6);
    Press(kOk);
    Frame(kOk);
    CHECK(g_reached == kOk);    // closed: the game has its buttons again

    // The downloaded ones, and removing one: that takes two presses.
    Frames(6);
    FsBoardBrowser::Open(true);
    CHECK(Wait([] { return Help() == "1 of 40 boards."; }));
    Press(kRight); Press(kRight); Press(kOk);
    CHECK(Have("board-7"));
    Press(kLeft); Press(kRight); Press(kOk);    // moving away takes the first press back
    CHECK(Have("board-7"));
    Press(kOk);
    CHECK(!Have("board-7"));
    CHECK(Wait([] { return Help() == "0 of 40 boards."; }));
    draw("nothing");

    // Back: first out of the board's buttons or a list of choices, then out of the screen. Never both at once.
    Press(kUp); Press(kRight); Press(kOk); Press(kUp); Press(kUp); Press(kUp); Press(kOk);    // Show: all boards
    CHECK(Help() == "40 boards by the Custom Street community.");
    Press(kOk);
    draw("choices");
    Frame(kBack); CHECK(g_reached == 0);
    Frame(kBack); CHECK(g_reached == 0);
    Frame();
    CHECK(g_shown != &g_menu);
    Press(kDown); Press(kRight);
    Frame(kBack); CHECK(g_reached == 0);
    Frame();
    Frame(kBack); CHECK(g_reached == kBack);
    CHECK(g_shown == &g_menu);
    Frames(6);
}

void WithController(const std::function<void(const std::string&)>& draw) {
    g_device = FsInput::Device::Pad;
    FsBoardBrowser::Open(false);
    CHECK(Wait([] { return Help() == "40 boards by the Custom Street community."; }));
    Press(kPageDown); Press(kFind);    // a page down and up
    Press(kUp);
    Press(kOk);    // the letters, from A
    Press(kDown); Press(kLeft); Press(kUp); Press(kLeft); Press(kLeft);
    Press(kOk);    // G
    CHECK(Help() == "0 of 40 boards.");
    Press(kDown); Press(kDown); Press(kDown); Press(kDown);
    draw("letters");
    Frame(kBack);    // closes only the letters
    CHECK(g_reached == 0);
    Frame();
    CHECK(g_shown != &g_menu);
    Press(kOk);    // the search is selected, as nothing fits
    for (int i = 0; i < 4; ++i) Press(kDown);
    Press(kRight);
    Press(kOk);    // Delete
    CHECK(Help() == "40 boards by the Custom Street community.");
    Press(kRight); Press(kOk);    // Done
    Frame(kBack);
    CHECK(g_reached == kBack);
    Frames(6);
    g_device = FsInput::Device::Keyboard;
}

void OverTheGameList(const std::function<void(const std::string&)>& draw) {
    g_gameList = true;
    Frames(3);
    Frame(kDown); CHECK(g_reached == kDown);    // the game's list still works
    Frame();
    draw("prompt");
    Click(160, 425);
    CHECK(FsBoardBrowser::CoversGameList());
    Frames(3);
    Frame(kDown); CHECK(g_reached == 0);
    Frame();
    Press(kUp);
    draw("over");
    Frame(kBack); CHECK(g_reached == 0 && !FsBoardBrowser::CoversGameList());
    Frame(kBack); CHECK(g_reached == 0);    // still held: not for the game
    Frame();
    Press(kFind);
    CHECK(FsBoardBrowser::CoversGameList());
    // The game's own boards are in it, and first.
    Frames(3);
    Type("ghost");
    Press(kOk); Press(kOk);
    CHECK(g_chosen == 10 && !FsBoardBrowser::CoversGameList());

    // A download for these rules, then on to choose it. With the mouse: search, the row, Download, Choose.
    Frames(3);
    FsBoardBrowser::OpenOverGameList();
    Frames(3);
    Type("board 4");    // Easy Rules, so it isn't here
    Type("\b\b\b\b\b\b\bmarco");
    Click(-100, 175);
    Frames(20);
    Click(40, 365);
    CHECK(Wait([] { return Have("board-9"); }));
    Frames(3);
    Click(40, 365);
    CHECK(g_chosen == 124 && !FsBoardBrowser::CoversGameList());
    FsBoardBrowser::OpenOverGameList();
    Frames(3);
    g_gameList = false;    // the game goes on
    Frames(6);
    CHECK(!FsBoardBrowser::CoversGameList());
}

// The one board that the small site has under every name.
void MakeBoard() {
    const fs::path files = g_folder / "board";
    fs::create_directories(files);
    std::ofstream(files / "b.yaml") << "name:\n  en: Test\ndesc:\n  en: A test.\nruleSet: Standard\ntheme: Mario\ninitialCash: 1000\ntargetAmount: 9000\nbaseSalary: 100\nsalaryIncrement: 50\nmaxDiceRoll: 6\n"
                                       "frbFiles:\n  - b\nbackground: bg101\nlooping:\n  mode: None\n  radius: 0\n  horizontalPadding: 0\n  verticalSquareCount: 0\ntourMode:\n  bankruptcyLimit: 1\n"
                                       "  opponent1: Mario\n  opponent2: Luigi\n  opponent3: Peach\n  clearRank: 2\n";
    boardfile::Board board;
    board.squares.resize(3);
    board.squares[0].type = boardfile::SquareType::Bank;
    board.squares[1].x = 64;
    board.squares[2].x = 128;
    const auto written = boardfile::writeBoard(board);
    std::ofstream(files / "b.frb", std::ios::binary).write(reinterpret_cast<const char*>(written.bytes.data()), static_cast<std::streamsize>(written.bytes.size()));
    const std::string command = "cd '" + files.string() + "' && python3 -m zipfile -c ../board.zip b.yaml b.frb";
    CHECK(std::system(command.c_str()) == 0);
}

std::string Get(const std::string& url, const fs::path& target, std::uint64_t, community::Progress&) {
    if (url == community::catalogUrl()) {
        std::ofstream(target, std::ios::binary) << Catalog();
        return {};
    }
    ++g_boardFiles;
    fs::copy_file(g_folder / "board.zip", target, fs::copy_options::overwrite_existing);
    return {};
}
std::string GetReal(const std::string& url, const fs::path& target, std::uint64_t, community::Progress&) {
    const std::string command = "curl -fsSL -o '" + target.string() + "' '" + url + "'";
    return std::system(command.c_str()) == 0 ? "" : "The site can't be reached.";
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_folder = argv[1];
    const bool look = argc > 2;
    try {
        fs::remove_all(g_folder / "boards");
        fs::remove_all(g_folder / "work");
        if (!look) MakeBoard();
        g_boards.emplace(g_folder / "boards", g_folder / "work", look ? GetReal : Get);
        g_shown = &g_menu;
        const float scale = look ? 1.5f : 1.0f;
        Runner runner(static_cast<int>(1280 * scale), static_cast<int>(720 * scale), 1.0f);
        runner.under = [] {
            ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(105, 185, 235, 255));
            FsBoardBrowser::Draw();
        };
        const auto draw = [&](const std::string& name) {
            FsBoardBrowser::BetweenFrames();
            runner.takeFonts();
            runner.frame(1);
            CHECK(runner.shot((g_folder / (name + ".ppm")).string()));
        };
        if (look) {
            FsBoardBrowser::Open(false);
            CHECK(Wait([] { return Help().rfind("4", 0) == 0; }));
            Frames(20);
            std::this_thread::sleep_for(std::chrono::seconds(2));
            Frame();
            draw("look");
            Frames(5);
            Press(kRight);
            draw("look-buttons");
            Type("yoshi");
            Frames(20);
            std::this_thread::sleep_for(std::chrono::seconds(1));
            g_device = FsInput::Device::Pad;
            Press(kUp); Press(kUp);
            Press(kOk);
            draw("look-letters");
            std::_Exit(0);
        }
        AsScreen(draw);
        std::printf("the screen, searching, downloading, playing and removing: passed\n");
        WithController(draw);
        std::printf("a controller and its letters: passed\n");
        OverTheGameList(draw);
        std::printf("over the game's own list, with the mouse: passed\n");
        std::fflush(stdout);
        std::_Exit(0);
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        std::fflush(stdout);
        std::_Exit(1);
    }
}
