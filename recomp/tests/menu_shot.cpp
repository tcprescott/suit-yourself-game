// menu_shot: runs the menu bar without the game, a window or a graphics card. It uses it with scripted mouse and
// keyboard steps, and saves pictures.
//
// (one command, split here)  clang++ -std=c++20 -I recomp/runtime/include -I IMGUI -I SDL/include recomp/tests/menu_shot.cpp
//       recomp/runtime/src/fs_menu.cpp IMGUI/imgui.cpp IMGUI/imgui_draw.cpp IMGUI/imgui_tables.cpp
//       IMGUI/imgui_widgets.cpp -o menu_shot
//   ./menu_shot --test
//   ./menu_shot [--size 1280x720] [--scale 1] STEP...
//
// Steps: bar:always  bar:edge  f10  key:down  letter:g  move:X,Y  down  up  click:X,Y  wait:FRAMES  shot:FILE.ppm
// IMGUI is Dear ImGui 1.91.9b, the version that WiiCompiled uses. fs_menu.cpp takes its spare font from
// ../boardeditor, where setup.sh puts libs/boardeditor: add -I libs/boardeditor/include for a plain checkout.
#include "fs_menu.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {
std::string g_done; // what was chosen last
bool g_fps = true;
int g_size = 1;

FsMenu::Item Does(const char* label, const char* what) {
    return FsMenu::Command(label, [what] { g_done = what; });
}

void Page() {
    static bool on = true;
    static int volume = 80;
    ImGui::Checkbox("Keep aspect ratio", &on);
    ImGui::TextDisabled("Shows black bars when the window has another shape.");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    ImGui::SliderInt("Master", &volume, 0, 100, "%d%%");
    if (ImGui::BeginCombo("Resolution", "Native (1x)")) ImGui::EndCombo();
    ImGui::Button("Use the default keys");
}

void BigPage() {
    for (int i = 0; i < 40; ++i) {
        ImGui::PushID(i);
        ImGui::Button("Row");
        ImGui::PopID();
    }
    ImGui::Separator();
    ImGui::TextUnformatted("A line that is much longer than a window should be, so it has to go on in the next line. It says nothing, "
                           "but the pages of the game have such lines, and one of them made the window wider than the screen.");
}
} // namespace

namespace FsMenu {
// The same shape as the game's menus, without what they need.
std::vector<Item> Bar() {
    std::vector<Item> sizes;
    int n = 0;
    for (const char* name : {"Auto (window size)", "Native (1x)", "1.5x", "2x", "3x", "4x", "6x", "8x"}) {
        sizes.push_back(Choice(name, n == g_size, [n] { g_size = n; }));
        ++n;
    }
    Item off = Does("Not &now", "off");
    off.enabled = false;
    return {
        Submenu("&Game", {Window("&Miis", "Miis", Page), Separator(), Does("E&xit", "exit")}),
        Submenu("&View", {Command("&Full screen", [] { g_done = "full"; }, "Alt+Enter"), Separator(),
                          Submenu("&Resolution", sizes), Submenu("Aspec&t ratio (after a restart)", {Does("16:9", "16:9"), Does("4:3", "4:3")}),
                          Toggle("&Keep aspect ratio", true, [] {}), Separator(),
                          Toggle("&Show FPS", g_fps, [] { g_fps = !g_fps; })}),
        Submenu("&Options", {Toggle("&Mute", false, [] {}, "Backslash"), Separator(), Window("&Controls", "Options", Page), Window("&Big page", "Options", BigPage)}),
        Submenu("&Tools", {Does("&Board editor", "editor"), Does("&Mods", "mods"), off}),
        Submenu("&Help", {Does("Open &data folder", "folder"), Separator(), Does("&About Suit Yourself", "about")}),
    };
}
} // namespace FsMenu

namespace {
class Runner {
public:
    Runner(int w, int h, float scale) : w_(w), h_(h), scale_(scale) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {static_cast<float>(w), static_cast<float>(h)};
        io.DeltaTime = 1.0f / 60;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
        FsMenu::BetweenFrames(scale, 1.0f);
        io.Fonts->GetTexDataAsAlpha8(&atlas_, &tw_, &th_);
        frame(2);
    }
    ~Runner() { ImGui::DestroyContext(); }

    std::function<void()> under;    // draws below the menu bar in every frame
    void takeFonts() { ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&atlas_, &tw_, &th_); }    // after one was added

    void frame(int n = 1) {
        for (; n > 0; --n) {
            ImGui::NewFrame();
            ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(60, 130, 90, 255));
            if (under) under();
            ImGui::GetIO().FontGlobalScale = scale_;
            FsMenu::SetBarMode(mode_, scale_);
            FsMenu::PushStyle(scale_);
            height_ = FsMenu::Draw(scale_);
            ImGui::GetIO().FontGlobalScale = 1.0f;
            FsMenu::PopStyle();
            ImGui::Render();
        }
    }
    void move(float x, float y) { ImGui::GetIO().AddMousePosEvent(x, y); frame(2); }
    void button(bool down) { ImGui::GetIO().AddMouseButtonEvent(0, down); frame(2); }
    void click(float x, float y) { move(x, y); button(true); button(false); }
    void key(FsMenu::Key k) { FsMenu::HandleKey(k); frame(2); }
    void letter(char c) { FsMenu::HandleLetter(c); frame(2); }
    void f10() { FsMenu::ToggleBar(); frame(2); }
    void bar(FsMenu::BarMode mode) { mode_ = mode; frame(2); }
    float height() const { return height_; }
    // Long enough for a submenu to open.
    void rest() { std::this_thread::sleep_for(std::chrono::milliseconds(300)); frame(2); }

    bool shot(const std::string& path) {
        std::vector<float> rgb(static_cast<std::size_t>(w_) * h_ * 3, 0.0f);
        const auto texel = [&](int x, int y) {
            return static_cast<float>(atlas_[std::clamp(y, 0, th_ - 1) * tw_ + std::clamp(x, 0, tw_ - 1)]) / 255;
        };
        const ImDrawData* data = ImGui::GetDrawData();
        for (const ImDrawList* list : data->CmdLists)
            for (const ImDrawCmd& cmd : list->CmdBuffer)
                for (unsigned n = 0; n + 2 < cmd.ElemCount; n += 3) {
                    const ImDrawVert* v[3];
                    for (unsigned k = 0; k < 3; ++k)
                        v[k] = &list->VtxBuffer[static_cast<int>(list->IdxBuffer[static_cast<int>(cmd.IdxOffset + n + k)] + cmd.VtxOffset)];
                    const auto edge = [](ImVec2 a, ImVec2 b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
                    float area = edge(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
                    if (area == 0) continue;
                    if (area < 0) { std::swap(v[1], v[2]); area = -area; }
                    const ImVec2 p = v[0]->pos, q = v[1]->pos, r = v[2]->pos;
                    const int x0 = static_cast<int>(std::max({0.0f, cmd.ClipRect.x, std::floor(std::min({p.x, q.x, r.x}))}));
                    const int y0 = static_cast<int>(std::max({0.0f, cmd.ClipRect.y, std::floor(std::min({p.y, q.y, r.y}))}));
                    const int x1 = static_cast<int>(std::min({static_cast<float>(w_), cmd.ClipRect.z, std::ceil(std::max({p.x, q.x, r.x}))}));
                    const int y1 = static_cast<int>(std::min({static_cast<float>(h_), cmd.ClipRect.w, std::ceil(std::max({p.y, q.y, r.y}))}));
                    const auto owns = [](ImVec2 a, ImVec2 b) { return (a.y == b.y && b.x > a.x) || b.y < a.y; };
                    for (int y = y0; y < y1; ++y)
                        for (int x = x0; x < x1; ++x) {
                            const float cx = static_cast<float>(x) + 0.5f, cy = static_cast<float>(y) + 0.5f;
                            const float e[3] = {edge(q, r, cx, cy), edge(r, p, cx, cy), edge(p, q, cx, cy)};
                            if (e[0] < 0 || e[1] < 0 || e[2] < 0 || (e[0] == 0 && !owns(q, r)) || (e[1] == 0 && !owns(r, p)) ||
                                (e[2] == 0 && !owns(p, q))) continue;
                            float u = 0, s = 0, c[4] = {};
                            for (int k = 0; k < 3; ++k) {
                                const float t = e[k] / area;
                                u += t * v[k]->uv.x;
                                s += t * v[k]->uv.y;
                                for (int i = 0; i < 4; ++i) c[i] += t * static_cast<float>(v[k]->col >> (8 * i) & 255) / 255;
                            }
                            u = u * static_cast<float>(tw_) - 0.5f;
                            s = s * static_cast<float>(th_) - 0.5f;
                            const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(s));
                            const float fx = u - static_cast<float>(ix), fy = s - static_cast<float>(iy);
                            const float a = c[3] * ((texel(ix, iy) * (1 - fx) + texel(ix + 1, iy) * fx) * (1 - fy) +
                                                    (texel(ix, iy + 1) * (1 - fx) + texel(ix + 1, iy + 1) * fx) * fy);
                            float* to = &rgb[(static_cast<std::size_t>(y) * w_ + x) * 3];
                            for (int i = 0; i < 3; ++i) to[i] += (c[i] - to[i]) * a;
                        }
                }
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << w_ << " " << h_ << "\n255\n";
        for (float f : rgb) out.put(static_cast<char>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255)));
        return static_cast<bool>(out);
    }

    bool step(const std::string& s) {
        const auto colon = s.find(':');
        const std::string what = s.substr(0, colon), arg = colon == std::string::npos ? "" : s.substr(colon + 1);
        float x = 0, y = 0;
        const int n = std::sscanf(arg.c_str(), "%f,%f", &x, &y);
        if (what == "f10") f10();
        else if (what == "bar") bar(arg == "always" ? FsMenu::BarMode::Always : FsMenu::BarMode::AtEdge);
        else if (what == "move" && n == 2) move(x, y);
        else if (what == "click" && n == 2) click(x, y);
        else if (what == "down") button(true);
        else if (what == "up") button(false);
        else if (what == "rest") rest();
        else if (what == "wait" && n == 1) frame(static_cast<int>(x));
        else if (what == "letter" && !arg.empty()) letter(arg[0]);
        else if (what == "shot") return shot(arg);
        else if (what == "key") {
            using FsMenu::Key;
            const std::vector<std::pair<const char*, Key>> keys{{"left", Key::Left}, {"right", Key::Right}, {"up", Key::Up},
                                                                {"down", Key::Down}, {"enter", Key::Enter}, {"escape", Key::Escape}};
            for (const auto& [name, k] : keys)
                if (arg == name) { key(k); return true; }
            return false;
        } else return false;
        return true;
    }

private:
    int w_, h_;
    float scale_;
    FsMenu::BarMode mode_ = FsMenu::BarMode::OnDemand;
    float height_ = 0.0f;
    unsigned char* atlas_ = nullptr;
    int tw_ = 0, th_ = 0;
};

int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { ++failures; std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); } } while (0)

int Test() {
    using FsMenu::Key;
    Runner r(1280, 720, 1.0f);
    const auto done = [] { std::string was = g_done; g_done.clear(); return was; };
    CHECK(!FsMenu::Active());
    CHECK(!FsMenu::HandleKey(Key::Down)); // the game's
    CHECK(!FsMenu::HandleLetter('g'));

    // F10 shows the bar and hides it; Escape goes back one step at a time.
    r.f10(); CHECK(FsMenu::BarShown());
    r.f10(); CHECK(!FsMenu::Active());
    r.f10(); r.key(Key::Down); r.key(Key::Escape); CHECK(FsMenu::BarShown());
    r.key(Key::Escape); CHECK(!FsMenu::Active());

    // Arrows and Enter: View > Full screen, then the item above the first, which is the last.
    r.f10(); r.key(Key::Right); r.key(Key::Down); r.key(Key::Enter); CHECK(done() == "full"); CHECK(!FsMenu::Active());
    r.f10(); r.key(Key::Right); r.key(Key::Down); r.key(Key::Up); r.key(Key::Enter); CHECK(!g_fps);
    // A submenu by keyboard, skipping separators, and back out of it.
    r.f10(); r.key(Key::Right); r.key(Key::Down); r.key(Key::Down); r.key(Key::Right); r.key(Key::Down); r.key(Key::Down); r.key(Key::Enter);
    CHECK(g_size == 2); CHECK(!FsMenu::Active());
    r.f10(); r.key(Key::Right); r.key(Key::Down); r.key(Key::Down); r.key(Key::Right); r.key(Key::Left); r.key(Key::Up); r.key(Key::Enter);
    CHECK(done() == "full");
    // Left from the first menu goes to the last.
    r.f10(); r.key(Key::Left); r.key(Key::Enter); r.key(Key::Enter); CHECK(done() == "folder");
    // Letters.
    r.f10(); r.letter('T'); r.letter('b'); CHECK(done() == "editor"); CHECK(!FsMenu::Active());
    r.f10(); r.letter('v'); r.letter('t'); r.key(Key::Down); r.key(Key::Enter); CHECK(done() == "4:3");
    // What is off can't be chosen.
    r.f10(); r.letter('t'); r.letter('n'); CHECK(done().empty()); CHECK(FsMenu::BarShown()); r.f10();

    // Mouse. Game is 0 to about 50 wide; items are 22 high below a 20 high bar.
    r.f10(); r.click(20, 10); r.click(60, 64); CHECK(done() == "exit"); CHECK(!FsMenu::Active());
    r.f10(); r.click(20, 10); r.click(20, 10); CHECK(FsMenu::BarShown()); r.move(60, 64); r.f10();
    r.f10(); r.click(900, 500); CHECK(!FsMenu::Active());                  // beside the menu
    r.f10(); r.move(20, 10); r.button(true); r.move(60, 64); r.button(false); CHECK(done() == "exit"); // pressed, dragged, let go
    r.f10(); r.click(20, 10); r.click(60, 47); CHECK(FsMenu::BarShown()); r.f10();                      // a separator
    r.f10(); r.click(20, 10); r.move(70, 10); r.click(100, 34); CHECK(done() == "full");               // over to View
    // Resting on an item opens its submenu, and the way to it may cross the next item.
    r.f10(); r.click(70, 10); r.move(100, 63); r.rest(); r.shot("/dev/null");
    r.move(200, 90); r.move(300, 90); r.click(330, 108); CHECK(g_size == 3 || g_size == 2); CHECK(!FsMenu::Active());

    // A window stays until it is closed, and blocks the game meanwhile.
    r.f10(); r.letter('g'); r.letter('m'); CHECK(!FsMenu::BarShown()); CHECK(FsMenu::Active());
    r.key(Key::Escape); CHECK(!FsMenu::Active());
    // A page that is too big for the screen: the window keeps to the screen, with Close in sight, after a small page too.
    for (const char* letters : {"c", "b", "c", "b"}) {
        r.f10(); r.letter('o'); r.letter(letters[0]); r.frame(8);
        const ImGuiWindow* window = ImGui::FindWindowByName("Options###menu window Options");
        CHECK(window != nullptr);
        if (window == nullptr) break;
        CHECK(window->Pos.x >= 0 && window->Pos.y >= 0);
        CHECK(window->Pos.x + window->Size.x <= 1280 && window->Pos.y + window->Size.y <= 720);
        CHECK(std::abs(window->Pos.x * 2 + window->Size.x - 1280) <= 2 && std::abs(window->Pos.y * 2 + window->Size.y - 720) <= 2);
        // As wide as its page, also after a wider one.
        const ImGuiWindow* page = window->DC.ChildWindows.empty() ? nullptr : window->DC.ChildWindows[0];
        CHECK(page != nullptr && window->Size.x - page->Size.x <= 2 * ImGui::GetStyle().WindowPadding.x + 30);
        r.click(window->Pos.x + window->Size.x - 40, window->Pos.y + window->Size.y - 22); // Close
        CHECK(!FsMenu::Active());
    }

    // In a window the bar is always there, and the game plays on until the bar is used.
    using FsMenu::BarMode;
    r.move(600, 400);
    CHECK(r.height() == 0);
    r.bar(BarMode::Always); CHECK(FsMenu::BarVisible()); CHECK(!FsMenu::Active()); CHECK(r.height() == 20);
    CHECK(!FsMenu::HandleKey(Key::Down)); CHECK(!FsMenu::HandleLetter('g')); CHECK(!FsMenu::MouseOnBar());
    r.click(600, 400); CHECK(!FsMenu::Active());
    r.move(20, 10); CHECK(FsMenu::MouseOnBar()); CHECK(!FsMenu::Active());
    r.click(700, 10); CHECK(!FsMenu::Active());                                                       // right of the menus
    r.click(20, 10); CHECK(FsMenu::Active()); r.click(60, 64); CHECK(done() == "exit"); CHECK(!FsMenu::Active());
    r.move(20, 10); r.button(true); r.move(60, 64); r.button(false); CHECK(done() == "exit");         // pressed, dragged, let go
    r.click(20, 10); r.move(70, 10); r.click(100, 34); CHECK(done() == "full");                       // over to View
    r.click(20, 10); r.click(900, 500); CHECK(!FsMenu::Active()); CHECK(FsMenu::BarVisible());
    r.click(20, 10); r.click(20, 10); r.key(Key::Escape); CHECK(!FsMenu::Active());
    r.f10(); CHECK(FsMenu::Active()); r.key(Key::Right); r.key(Key::Down); r.key(Key::Enter); CHECK(done() == "full");
    CHECK(!FsMenu::Active()); CHECK(FsMenu::BarVisible());
    r.f10(); r.f10(); CHECK(!FsMenu::Active()); CHECK(r.height() == 20);

    // In full screen it comes when the mouse is at the top, and goes when the mouse leaves it.
    r.move(600, 400); r.bar(BarMode::AtEdge); CHECK(!FsMenu::BarVisible()); CHECK(r.height() == 0);
    r.move(600, 10); CHECK(!FsMenu::BarVisible());
    r.move(600, 0); CHECK(FsMenu::BarVisible()); CHECK(!FsMenu::Active()); CHECK(FsMenu::MouseOnBar());
    r.move(20, 10); CHECK(FsMenu::BarVisible());
    r.click(20, 10); r.move(60, 64); CHECK(FsMenu::BarVisible()); r.click(60, 64); CHECK(done() == "exit"); // stays while in use
    CHECK(!FsMenu::BarVisible());
    r.move(600, 0); r.move(600, 300); CHECK(!FsMenu::BarVisible()); CHECK(!FsMenu::MouseOnBar());
    r.button(true); r.move(600, 0); CHECK(!FsMenu::BarVisible()); r.button(false); r.move(600, 300);  // dragged there
    r.f10(); CHECK(FsMenu::BarVisible()); r.key(Key::Escape); CHECK(!FsMenu::BarVisible());

    std::printf(failures == 0 ? "all passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    int w = 1280, h = 720;
    float scale = 1.0f;
    int i = 1;
    for (; i < argc && std::strncmp(argv[i], "--", 2) == 0; ++i) {
        if (std::strcmp(argv[i], "--test") == 0) return Test();
        if (i + 1 >= argc) return 2;
        if (std::strcmp(argv[i], "--size") == 0) std::sscanf(argv[++i], "%dx%d", &w, &h);
        else if (std::strcmp(argv[i], "--scale") == 0) std::sscanf(argv[++i], "%f", &scale);
    }
    Runner r(w, h, scale);
    for (; i < argc; ++i)
        if (!r.step(argv[i])) { std::printf("can't do: %s\n", argv[i]); return 2; }
    return 0;
}
