// mods_menu: Suit Yourself > Mods without the game, with keys and the mouse. It runs the game's own code for the panel
// (hle/fs_mods_menu.cpp, fs_panel_art.cpp) and the real list of built-in mods, with a stand-in for the game's menus and
// for turning mods on. Built and run by mods_menu.sh.
//   mods_menu FOLDER     tests, and draws pictures into FOLDER
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

#include "fs_builtin_mods.h"
#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_list_panel.h"
#include "fs_mods.h"
#include "fs_mods_menu.h"
#include "fs_own_screens.h"
#include "fs_picture_text.h"
#include "fs_test_state.h"
#include "mod_editor.h"

// ---- what the game has for these ----

namespace {
FsInput::Pointer g_pointer;
bool g_click = false;
int g_wheel = 0, g_language = 0;
std::string g_edited = "-";
std::vector<FsMods::Listed> g_list;
const FsGameMenu::Screen g_menu{};
constexpr uint32_t kUp = 8, kDown = 4, kLeft = 1, kRight = 2, kOk = 0x800, kBack = 0x400, kTabBefore = 0x100, kTabAfter = 0x200;
}
namespace FsGameMenu {
void Refresh() {}
std::string Words(const char* english, const char* french, const char* spanish) { return g_language == 0 ? english : g_language == 1 ? french : spanish; }
} // namespace FsGameMenu
namespace FsOwnScreens { const FsGameMenu::Screen& OwnMenu() { return g_menu; } }
namespace FsInput {
Pointer GetPointer() { return g_pointer; }
bool ClickStillDown() { return false; }
bool TakeClick() { return std::exchange(g_click, false); }
int TakeWheel() { return std::exchange(g_wheel, 0); }
} // namespace FsInput
namespace FsMods {
std::vector<Listed> List() { return g_list; }
void Turn(const std::string& name, bool on) {
    for (Listed& mod : g_list)
        if (mod.name == name) mod.chosenOff = !on, mod.state = on ? Listed::State::On : Listed::State::None;
}
} // namespace FsMods
namespace ModEditor { void Open(const std::string& mod) { g_edited = mod; } }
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

uint32_t g_reached = 0;    // the buttons that got through to the game in the last frame
void Frame(uint32_t held = 0) {
    uint32_t hold = held, other = 0;
    FsListPanel::TakeButtons(hold, other);
    g_reached = hold | other;
    FsModsMenu::Screen().each();
}
void Press(uint32_t button) { Frame(button); Frame(); }
void Mouse(float x, float y, bool click) {
    g_pointer = {x / FsPictureText::Picture()->halfWidth, y / 240 - 1, true, true, true};
    g_click = click;
    Frame();
    g_pointer = {};
    g_click = false;
    Frame();
}
void Close() { for (int i = 0; i < 6; ++i) { uint32_t none = 0, other = 0; FsListPanel::TakeButtons(none, other); } }
// The panel opens where it was left.
void Open() { Frame(); while (FsListPanel::Tab() != 0) Press(kTabAfter); while (FsListPanel::Selected() != (g_list.empty() ? "" : g_list[0].name)) Press(kUp); }
std::string Help() { return FsModsMenu::Screen().buttons()[0].help; }
std::string On() {
    std::string on;
    for (const auto& mod : g_list) if (!mod.chosenOff) on += (on.empty() ? "" : ", ") + mod.name;
    return on;
}
void OnlyBuiltIn() {
    g_list.clear();
    for (const auto& mod : FsMods::BuiltInMods()) g_list.push_back({mod.name, {}, FsMods::Listed::State::None, {}, false, false, true, &mod});
}

void TestPanel() {
    OnlyBuiltIn();
    CHECK(g_list.size() == 8);
    Frame(kOk);    // what opened the screen is still held
    Frame(kOk);
    CHECK(On().empty());
    Frame();
    CHECK(Help() == "No mod is on: the game plays as the original.");
    Press(kDown); Press(kOk);
    CHECK(On() == "Tax office takes 5%" && Help() == "1 mod is on.");
    Press(kTabAfter); Press(kTabAfter);    // Computers, with one mod
    Press(kOk);
    CHECK(On() == "Tax office takes 5%, Computers notice all stock" && Help() == "2 mods are on.");
    Press(kRight); Press(kOk);    // Looks
    CHECK(On().ends_with("Gentler dice throw"));
    Press(kTabBefore); Press(kLeft); Press(kLeft); Press(kLeft);    // round to Yours, which is empty
    Press(kOk);
    CHECK(Help() == "3 mods are on.");
    Press(kDown); Press(kOk);
    CHECK(g_edited.empty());    // the editor, without a mod
    // Turning all off takes two presses, and moving away takes the first back.
    Press(kRight); Press(kOk);
    Press(kLeft); Press(kRight); Press(kOk);
    CHECK(Help() == "3 mods are on.");
    Press(kOk);
    CHECK(On().empty());
    Frame(kBack); CHECK(g_reached == kBack);
    Close();

    // To the end of the list, which scrolls, and with the mouse: pointing selects, a click switches.
    Open();
    for (int i = 0; i < 6; ++i) Press(kDown);
    Press(kOk);
    CHECK(On() == "World Tour colors");
    Mouse(-100, 166, false);    // the first in view, now that it has scrolled by one
    CHECK(On() == "World Tour colors");
    Press(kOk);
    CHECK(On() == "Tax office takes 5%, World Tour colors");
    Mouse(-100, 166, true);
    CHECK(On() == "World Tour colors");
    Mouse(0, 136, true);    // Computers
    Mouse(-100, 166, true);
    CHECK(On() == "Computers notice all stock, World Tour colors");
    Mouse(-100, 194, true);    // below the only one there
    CHECK(Help() == "2 mods are on.");
    Mouse(0, 342, true); Mouse(0, 342, true);
    CHECK(On().empty());
    g_list.clear();    // and nothing breaks without any
    Frame(); Press(kOk); Press(kDown); Press(kUp);
    Close();
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path folder = argv[1];
    try {
        Runner runner(1920, 1080, 1.0f);
        TestPanel();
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
        OnlyBuiltIn();
        FsMods::Turn("Tax office takes 5%", true);
        FsMods::Turn("Gentler dice throw", true);
        Open(); Press(kDown);
        draw("all");
        Close();
        std::ofstream(folder / "robin_hood.luau") << "-- Every few turns, the player in the lead pays the one in last place.\nlocal TURNS = 8\n";
        using State = FsMods::Listed::State;
        g_list.insert(g_list.begin(), {{"Salaries for a very long weekend with the whole family.luau", folder / "none.luau", State::None, "", false, false, true},
                                       {"robin_hood.luau", folder / "robin_hood.luau", State::On, "", false},
                                       {"textures", {}, State::None, "", true, true},
                                       {"unfinished.luau", folder / "none.luau", State::Off, "line 12: expected 'end' (to close 'function' at line 3), got <eof>", false}});
        Open(); Press(kLeft); Press(kDown);
        draw("yours");
        Press(kDown); Press(kDown);
        draw("problem");
        g_language = 1;
        Close(); Open();
        for (int i = 0; i < 7; ++i) Press(kDown);
        draw("french");
        g_language = 2;
        Press(kDown);
        draw("spanish");
        std::printf("pictures: %s\n", folder.string().c_str());
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        return 1;
    }
    return 0;
}
