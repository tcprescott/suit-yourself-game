// statistics: "More records" without the game, with keys and the mouse. It runs the game's own code for it
// (hle/fs_statistics_page.cpp, fs_panel_art.cpp, fs_picture_text.cpp) with made-up matches and a stand-in for the game's
// menus. Built and run by statistics.sh.
//   statistics FOLDER     tests, and draws pictures into FOLDER
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <cstdlib>
#include <stdexcept>
#include <utility>

#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_match_log.h"
#include "fs_picture_text.h"
#include "fs_statistics_match.h"
#include "fs_statistics_page.h"
#include "no_memory.h"

// ---- what the game has for these ----

namespace {
const FsGameMenu::Screen* g_shown = nullptr;
uint32_t g_left = 0;
FsInput::Pointer g_pointer;
bool g_click = false;
int g_wheel = 0, g_language = 0;
std::vector<FsStatistics::Match> g_finished;

constexpr uint32_t kUp = 8, kDown = 4, kLeft = 1, kRight = 2, kOk = 0x800, kBack = 0x400, kNext = 0x200, kPrevious = 0x100;
}
namespace FsGameMenu {
void Open(const Screen& screen) { g_shown = &screen; }
void Leave(uint32_t scene, bool) { g_left = scene; }
void Refresh() {}
std::string Words(const char* english, const char* french, const char* spanish) { return g_language == 1 ? french : g_language == 2 ? spanish : english; }
} // namespace FsGameMenu
namespace FsInput {
Pointer GetPointer() { return g_pointer; }
bool TakeClick() { return std::exchange(g_click, false); }
void SetOver(Over) {}
int TakeWheel() { return std::exchange(g_wheel, 0); }
} // namespace FsInput
namespace MatchLog {
std::string NameOfBoard(int map) { return map == 3 ? "Castle Trodain" : map == 4 ? "Delfino Plaza" : ""; }
} // namespace MatchLog
namespace FsStatistics {
std::vector<Match> OfThisSave() { return g_finished; }
} // namespace FsStatistics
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

uint32_t g_reached = 0;    // the buttons that got through to the game in the last frame

void Frame(uint32_t held = 0) {
    uint32_t hold = held, other = 0;
    FsStatisticsPage::TakeButtons(hold, other);
    g_reached = hold | other;
    if (g_shown->each) g_shown->each();
    if ((g_reached & kBack) != 0 && g_shown->parent != nullptr) g_shown = g_shown->parent;
}
void Frames(int n) { while (n-- > 0) Frame(); }
void Press(uint32_t button) { Frame(button); Frame(); }
std::string Help() { return g_shown->buttons()[0].help; }
void Point(float x, float y, bool click) {
    g_pointer = {x / FsPictureText::Picture()->halfWidth, y / 240 - 1, true, true, true};
    g_click = click;
    Frame();
    g_pointer = {};
    Frame();
}

// Twenty matches, some days apart. Every third one is won.
void Play() {
    for (int i = 0; i < 20; ++i) {
        FsStatistics::Match match;
        match.time = 1799000000 + i * 90000;
        match.seconds = i == 4 ? -1 : 2400 + i * 130;
        match.board = i % 4 == 0 ? "custom/Sky Harbour" : i % 4 == 1 ? "4" : i % 5 == 0 ? "custom/A board with a name that is much too long for its column" : "3";
        match.boardName = i % 4 == 0 ? "Sky Harbour" : i % 5 == 0 ? "A board with a name that is much too long for its column" : "An old name";
        match.target = 12000;
        match.rounds = 24 + i % 7;
        match.die = i == 2 ? 8 : 6;
        match.allRolls = i != 18;
        match.own = i % 3;
        const std::pair<int, const char*> others[] = {{12, "Mario"}, {3 + i % 5, i % 5 == 0 ? "Slime" : i % 5 == 1 ? "Peach" : i % 5 == 2 ? "Yoshi" : i % 5 == 3 ? "Kiryl" : "Platypunk"}, {-1, i % 2 == 0 ? "Ben" : "Anna"}};
        for (const auto& [character, name] : others) match.players.push_back({character, name, 9000 - 1250 * static_cast<int>(match.players.size()), {3, 5, 2, 6, 4, 4}});
        match.players.insert(match.players.begin() + match.own, {-1, "Synack", 13480 - 3000 * match.own + i * 7, {4 + i % 3, 5, 5, 3 + i % 2, 6, 4}});
        if (match.die == 8) match.players[static_cast<size_t>(match.own)].rolls = {1, 2, 3, 4, 5, 6, 7, 8};
        g_finished.push_back(std::move(match));
    }
}

void OpenPages() {
    g_shown = &FsStatisticsPage::Records();
    const auto buttons = g_shown->buttons();
    CHECK(buttons.size() == 4);
    buttons[3].chosen();
    CHECK(g_shown != &FsStatisticsPage::Records());
    Frames(2);
}

void Keys(const std::function<void(const std::string&)>& draw) {
    // Nobody has finished a match yet.
    OpenPages();
    draw("empty");
    Press(kOk); Press(kDown); Press(kRight);
    Frame(kBack);
    CHECK(g_reached == kBack && g_shown == &FsStatisticsPage::Records());
    Frame(kBack); CHECK(g_reached == kBack);    // closed: the game has its buttons again
    Frames(6);
    Frame(kOk); CHECK(g_reached == kOk);
    Frame();

    Play();
    OpenPages();
    CHECK(Help().rfind("Your finished matches since 1/", 0) == 0);
    draw("overview");
    Press(kNext); draw("boards");
    Frame(kNext); CHECK(g_reached == 0);
    Frame(); draw("opponents");
    Press(kDown); Press(kDown); Press(kDown); Press(kDown); Press(kDown);
    Press(kRight);
    CHECK(Help().rfind("Rolls: ", 0) == 0);
    draw("dice");
    Press(kPrevious); Press(kLeft); Press(kPrevious);
    CHECK(Help().rfind("Your finished", 0) == 0);
    Press(kPrevious);    // round to the last
    CHECK(Help().rfind("Choose a match", 0) == 0);
    draw("matches");
    for (int i = 0; i < 9; ++i) Press(kDown);
    draw("matches-further");
    const std::string list = Help();
    Press(kOk);
    CHECK(Help() != list);
    draw("match");
    const std::string tenth = Help();
    Press(kUp); CHECK(Help() != tenth);
    Press(kDown); CHECK(Help() == tenth);
    Frame(kBack); CHECK(g_reached == 0 && Help() == list);    // only the match closes
    Frame(kBack); CHECK(g_reached == 0);                      // and still held it leaves nothing else
    Frame();
    draw("matches-again");
    for (int i = 0; i < 30; ++i) Press(kDown);    // to the end and not past it
    Press(kOk);
    CHECK(Help() != list && Help() != tenth);
    Press(kDown);
    draw("first-match");
    Press(kBack);
    Press(kBack);
    CHECK(g_shown == &FsStatisticsPage::Records());
    Frames(6);
    g_left = 0;
    g_shown->back();
    CHECK(g_left == FsGameMenu::kCollection);
    g_shown->buttons()[2].chosen();
    CHECK(g_left == 0x16);
}

void Mouse() {
    OpenPages();
    Point(210, 130, true);    // Matches
    CHECK(Help().rfind("Choose a match", 0) == 0);
    Point(0, 300, false);
    CHECK(Help().rfind("Choose a match", 0) == 0);
    g_wheel = -3;
    Frame();
    Point(0, 222, true);
    const std::string help = Help();
    CHECK(help.rfind("Choose", 0) != 0);
    Press(kBack);
    for (int i = 0; i < 4; ++i) Press(kUp);    // the fifth match was clicked
    Press(kOk);
    const std::string first = Help();
    Press(kDown); Press(kDown); Press(kDown); Press(kDown);
    CHECK(Help() == help && first != help);
    Point(-210, 130, true);
    CHECK(Help().rfind("Your finished", 0) == 0);
    Point(0, 450, true);      // beside everything
    CHECK(Help().rfind("Your finished", 0) == 0);
    Press(kBack);
    Frames(6);
}

void Languages(const std::function<void(const std::string&)>& draw) {
    const char* names[] = {"en", "fr", "es"};
    for (g_language = 1; g_language <= 2; ++g_language) {
        OpenPages();
        for (int tab = 0; tab < 5; ++tab, Press(kNext)) draw(std::string(names[g_language]) + "-" + std::to_string(tab + 1));
        Press(kPrevious);
        Press(kOk);
        draw(std::string(names[g_language]) + "-match");
        Press(kBack); Press(kBack);
        Frames(6);
    }
    g_language = 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string folder = argv[1];
    try {
        Runner runner(1280, 720, 1.0f);
        runner.under = [] {
            ImDrawList& list = *ImGui::GetBackgroundDrawList();
            list.AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(120, 175, 240, 255));
            const auto picture = FsPictureText::Picture();
            if (!picture) return;
            // About where the game writes the title and the help line.
            list.AddRectFilled(picture->at(-picture->halfWidth, 84), picture->at(picture->halfWidth, 113.6f), IM_COL32(34, 40, 56, 255));
            FsPictureText::Write(list, picture->at(-255, 88), 17.5f * picture->unit, IM_COL32_WHITE, Help(), 510 * picture->unit, FsPictureText::Side::Left, 0.4f * picture->unit);
            FsStatisticsPage::Draw();
        };
        g_shown = &FsStatisticsPage::Records();
        const auto draw = [&](const std::string& name) {
            FsStatisticsPage::BetweenFrames();
            runner.takeFonts();
            runner.frame(1);
            CHECK(runner.shot(folder + "/" + name + ".ppm"));
        };
        Keys(draw);
        std::printf("the pages with keys: passed\n");
        Mouse();
        std::printf("the pages with the mouse: passed\n");
        Languages(draw);
        std::fflush(stdout);
        std::_Exit(0);
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        std::fflush(stdout);
        std::_Exit(1);
    }
}
