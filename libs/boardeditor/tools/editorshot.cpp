// editorshot: runs the editor without a window or graphics card. It follows a
// script of mouse and keyboard steps and saves pictures, so the screen can be
// looked at and tested anywhere.
//
//   editorshot [--size 1920x1080] [--density 1] [--board FILE.yaml] [--csmm] STEP...
//   editorshot --test
//
// Steps: move:X,Y  down  up  rdown  rup  wheel:N  key:NAME  chord:MOD+NAME  text:WORDS
//        click:X,Y  drag:X1,Y1,X2,Y2  wait:FRAMES  shot:FILE.ppm
// Positions count in a 1920x1080 picture, whatever the size.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include <imgui.h>

#include "boardeditor/editor.h"

namespace {

struct Screen {
    int w, h;
    std::vector<float> rgb;
};

// Draws ImGui's triangles in software.
void render(const ImDrawData* data, const unsigned char* atlas, int tw, int th, Screen& out) {
    out.rgb.assign(static_cast<std::size_t>(out.w) * out.h * 3, 0);
    const auto texel = [&](int x, int y) {
        x = std::clamp(x, 0, tw - 1);
        y = std::clamp(y, 0, th - 1);
        return static_cast<float>(atlas[y * tw + x]) / 255;
    };
    for (const ImDrawList* list : data->CmdLists) {
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) continue;
            for (unsigned n = 0; n + 2 < cmd.ElemCount; n += 3) {
                const ImDrawVert* v[3];
                for (unsigned k = 0; k < 3; ++k)
                    v[k] = &list->VtxBuffer[static_cast<int>(
                        list->IdxBuffer[static_cast<int>(cmd.IdxOffset + n + k)] + cmd.VtxOffset)];
                float area = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) -
                             (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y);
                if (area == 0) continue;
                if (area < 0) {
                    std::swap(v[1], v[2]);
                    area = -area;
                }
                const auto low = [&](float a, float b, float c) { return std::min({a, b, c}); };
                const auto high = [&](float a, float b, float c) { return std::max({a, b, c}); };
                const ImVec2 &p = v[0]->pos, &q = v[1]->pos, &r = v[2]->pos;
                const int x0 = static_cast<int>(std::max({0.0f, cmd.ClipRect.x, std::floor(low(p.x, q.x, r.x))}));
                const int y0 = static_cast<int>(std::max({0.0f, cmd.ClipRect.y, std::floor(low(p.y, q.y, r.y))}));
                const int x1 = static_cast<int>(std::min({static_cast<float>(out.w), cmd.ClipRect.z, std::ceil(high(p.x, q.x, r.x))}));
                const int y1 = static_cast<int>(std::min({static_cast<float>(out.h), cmd.ClipRect.w, std::ceil(high(p.y, q.y, r.y))}));
                const auto edge = [](const ImVec2& a, const ImVec2& b, float x, float y) {
                    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
                };
                // Pixels on a shared edge belong to one triangle only.
                const auto owns = [](const ImVec2& a, const ImVec2& b) {
                    return (a.y == b.y && b.x > a.x) || b.y < a.y;
                };
                for (int y = y0; y < y1; ++y) {
                    for (int x = x0; x < x1; ++x) {
                        const float cx = static_cast<float>(x) + 0.5f, cy = static_cast<float>(y) + 0.5f;
                        const float w0 = edge(q, r, cx, cy), w1 = edge(r, p, cx, cy), w2 = edge(p, q, cx, cy);
                        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                        if ((w0 == 0 && !owns(q, r)) || (w1 == 0 && !owns(r, p)) || (w2 == 0 && !owns(p, q))) continue;
                        const float t[3] = {w0 / area, w1 / area, w2 / area};
                        float u = 0, s = 0, c[4] = {0, 0, 0, 0};
                        for (int k = 0; k < 3; ++k) {
                            u += t[k] * v[k]->uv.x;
                            s += t[k] * v[k]->uv.y;
                            for (int i = 0; i < 4; ++i)
                                c[i] += t[k] * static_cast<float>(v[k]->col >> (8 * i) & 255) / 255;
                        }
                        u = u * static_cast<float>(tw) - 0.5f;
                        s = s * static_cast<float>(th) - 0.5f;
                        const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(s));
                        const float fx = u - static_cast<float>(ix), fy = s - static_cast<float>(iy);
                        const float alpha = c[3] * ((texel(ix, iy) * (1 - fx) + texel(ix + 1, iy) * fx) * (1 - fy) +
                                                    (texel(ix, iy + 1) * (1 - fx) + texel(ix + 1, iy + 1) * fx) * fy);
                        float* to = &out.rgb[(static_cast<std::size_t>(y) * out.w + x) * 3];
                        for (int i = 0; i < 3; ++i) to[i] += (c[i] - to[i]) * alpha;
                    }
                }
            }
        }
    }
}

class Runner {
public:
    // density: pixels for each of ImGui's units, as on a Mac's Retina screen. Only the fonts notice.
    Runner(int w, int h, boardeditor::Host host, float density = 1) : screen_{w, h, {}}, editor_(std::move(host)) {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {static_cast<float>(w), static_cast<float>(h)};
        io.DeltaTime = 1.0f / 60;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
        scale_ = std::min(io.DisplaySize.x / 1920, io.DisplaySize.y / 1080);
        editor_.loadFonts(scale_ * density);
        io.Fonts->GetTexDataAsAlpha8(&atlas_, &tw_, &th_);
        frame(3);
    }
    ~Runner() { ImGui::DestroyContext(); }

    boardeditor::Document& document() { return editor_.document(); }
    boardeditor::Editor& editor() { return editor_; }
    bool open() const { return open_; }

    void frame(int n = 1) {
        for (; n > 0; --n) {
            ImGui::NewFrame();
            if (open_) open_ = editor_.draw();
            ImGui::Render();
        }
    }
    void move(float x, float y) {
        ImGui::GetIO().AddMousePosEvent(x * scale_, y * scale_);
        frame(2);
    }
    void button(int which, bool down) {
        ImGui::GetIO().AddMouseButtonEvent(which, down);
        frame(2);
    }
    void click(float x, float y) {
        move(x, y);
        button(0, true);
        button(0, false);
    }
    void drag(float x0, float y0, float x1, float y1, int which = 0) {
        move(x0, y0);
        button(which, true);
        for (int i = 1; i <= 4; ++i) {
            const float t = static_cast<float>(i) / 4;
            move(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
        }
        button(which, false);
    }
    void key(ImGuiKey k, ImGuiKey mod = ImGuiKey_None) {
        ImGuiIO& io = ImGui::GetIO();
        if (mod != ImGuiKey_None) io.AddKeyEvent(mod, true);
        io.AddKeyEvent(k, true);
        frame();
        io.AddKeyEvent(k, false);
        if (mod != ImGuiKey_None) io.AddKeyEvent(mod, false);
        frame();
    }
    void type(const char* text) {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frame(2);
    }
    bool shot(const std::string& path) {
        render(ImGui::GetDrawData(), atlas_, tw_, th_, screen_);
        std::ofstream out(path, std::ios::binary);
        out << "P6\n" << screen_.w << " " << screen_.h << "\n255\n";
        for (float v : screen_.rgb) out.put(static_cast<char>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)));
        return static_cast<bool>(out);
    }
    bool step(const std::string& s);

private:
    Screen screen_;
    boardeditor::Editor editor_;
    unsigned char* atlas_ = nullptr;
    int tw_ = 0, th_ = 0;
    float scale_ = 1;
    bool open_ = true;
};

ImGuiKey findKey(const std::string& name) {
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
        if (name == ImGui::GetKeyName(static_cast<ImGuiKey>(k))) return static_cast<ImGuiKey>(k);
    return ImGuiKey_None;
}

bool Runner::step(const std::string& s) {
    const auto colon = s.find(':');
    const std::string what = s.substr(0, colon);
    const std::string arg = colon == std::string::npos ? "" : s.substr(colon + 1);
    float a = 0, b = 0, c = 0, d = 0;
    const int n = std::sscanf(arg.c_str(), "%f,%f,%f,%f", &a, &b, &c, &d);
    if (what == "move" && n == 2) move(a, b);
    else if (what == "click" && n == 2) click(a, b);
    else if (what == "drag" && n == 4) drag(a, b, c, d);
    else if (what == "down") button(0, true);
    else if (what == "up") button(0, false);
    else if (what == "rdown") button(1, true);
    else if (what == "rup") button(1, false);
    else if (what == "wheel" && n == 1) { ImGui::GetIO().AddMouseWheelEvent(0, a); frame(2); }
    else if (what == "wait" && n == 1) frame(static_cast<int>(a));
    else if (what == "text") type(arg.c_str());
    else if (what == "key" && findKey(arg) != ImGuiKey_None) key(findKey(arg));
    else if (what == "chord" && arg.find('+') != std::string::npos) {
        const std::string mod = arg.substr(0, arg.find('+'));
        key(findKey(arg.substr(arg.find('+') + 1)), mod == "Ctrl" ? ImGuiMod_Ctrl : ImGuiMod_Shift);
    }
    else if (what == "shot") return shot(arg);
    else return false;
    return true;
}

int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

// A board that can be played: a round of a bank and three districts, the suits among them.
std::string makeRound(const std::filesystem::path& folder) {
    using boardfile::SquareType;
    constexpr int count = 16;
    boardfile::Board board;
    for (int i = 0; i < count; ++i) {
        boardfile::Square s;
        const int side = i / 4, along = i % 4;
        s.x = static_cast<std::int16_t>((side == 0 ? along : side == 1 ? 4 : side == 2 ? 4 - along : 0) * 64);
        s.y = static_cast<std::int16_t>((side == 0 ? 0 : side == 1 ? along : side == 2 ? 4 : 4 - along) * 64);
        const auto before = static_cast<std::uint8_t>((i + count - 1) % count);
        const auto after = static_cast<std::uint8_t>((i + 1) % count);
        s.waypoints[0] = {before, {after, boardfile::kNoSquare, boardfile::kNoSquare}};
        s.waypoints[1] = {after, {before, boardfile::kNoSquare, boardfile::kNoSquare}};
        constexpr SquareType suits[] = {SquareType::Spade, SquareType::Heart, SquareType::Diamond,
                                        SquareType::Club};
        if (i == 0) {
            s.type = SquareType::Bank;
        } else if (i % 4 == 2) {
            s.type = suits[side];
        } else {
            s.type = SquareType::Property;
            s.param = static_cast<std::uint8_t>((i - 1) * 3 / (count - 1));
            s.value = 200;
            s.price = 30;
            s.shopModel = 20;
        }
        board.squares.push_back(s);
    }
    boardfile::BoardSettings settings = boardeditor::Document().state().settings; // as in a new board
    settings.name["en"] = "Round";
    std::vector<boardfile::Board> layouts{board};
    const std::string path = (folder / "Round" / "Round.yaml").string();
    return boardfile::savePackage(settings, layouts, path).empty() ? path : "";
}

// Makes, changes, saves and reopens a board with the mouse and keyboard.
int test() {
    using boardfile::SquareType;
    const auto folder = std::filesystem::temp_directory_path() /
                        ("boardeditor_" + std::to_string(std::random_device{}()));
    std::string played;
    boardeditor::Host host;
    host.folder = folder.string();
    host.play = [&](const std::string& path) {
        played = path;
        return std::string("not here");
    };
    {
        Runner r(1280, 720, host);
        auto& doc = r.document();
        CHECK(doc.count() == 1 && !doc.unsaved());
        // The bank is in the middle, 96 pixels wide.
        const float x = 1920 / 2 - 50, y = 134 + (1080 - 134 - 64) / 2.0f;
        r.click(52, 290); // shop
        r.click(x + 96, y);
        r.click(x + 192, y);
        CHECK(doc.count() == 3 && doc.square(1).type == SquareType::Property);
        CHECK(doc.square(1).x == 64 && doc.square(2).x == 128 && doc.square(2).y == 0);
        CHECK(boardeditor::isLinked(doc.board(), 0, 1) && boardeditor::isLinked(doc.board(), 1, 2));

        r.key(ImGuiKey_Escape);
        r.drag(x + 192, y, x + 96, y + 96);
        CHECK(doc.square(2).x == 64 && doc.square(2).y == 64);
        CHECK(boardeditor::isLinked(doc.board(), 1, 2));
        r.key(ImGuiKey_Z, ImGuiMod_Ctrl);
        CHECK(doc.square(2).x == 128);
        r.key(ImGuiKey_Y, ImGuiMod_Ctrl);
        CHECK(doc.square(2).x == 64);
        r.key(ImGuiKey_Escape);
        r.drag(x + 40, y - 80, x + 190, y + 150); // around both shops, not the bank
        r.key(ImGuiKey_Delete);
        CHECK(doc.count() == 1);
        r.key(ImGuiKey_Z, ImGuiMod_Ctrl);
        CHECK(doc.count() == 3 && doc.unsaved());

        r.key(ImGuiKey_S, ImGuiMod_Ctrl);
        CHECK(!doc.unsaved());
        CHECK(std::filesystem::exists(folder / "New_board" / "New_board.yaml"));
        r.key(ImGuiKey_Escape);
        r.click(1705, 42); // test play, which a board with errors can't
        CHECK(r.open() && played.empty());
    }
    {
        Runner r(1920, 1080, host);
        const std::string round = makeRound(folder);
        CHECK(!round.empty() && r.document().open(round).empty());
        for (const auto& issue : r.document().issues()) std::printf("%s\n", issue.message.c_str());
        CHECK(!boardfile::hasErrors(r.document().issues()));
        r.frame(2);
        r.click(1705, 42);
        CHECK(r.open() && played == round);
    }
    {
        Runner r(1920, 1080, host);
        CHECK(r.document().open((folder / "New_board" / "New_board.yaml").string()).empty());
        CHECK(r.document().count() == 3);
        r.frame(2);
        r.click(1848, 42); // exit
        CHECK(!r.open());
    }
    {
        // Leaving is the player's choice while there are unsaved changes.
        Runner r(1920, 1080, host);
        r.click(52, 290);
        r.click(1920 / 2 + 46, 134 + (1080 - 134 - 64) / 2.0f);
        CHECK(r.document().unsaved() && !r.editor().leaving());
        r.editor().leave();
        CHECK(r.editor().leaving());
        r.frame(2);
        CHECK(r.open() && r.editor().leaving());
        r.key(ImGuiKey_Escape);
        CHECK(r.open() && !r.editor().leaving());
        r.editor().leave();
        r.frame(2);
        r.click(960, 565); // don't save
        CHECK(!r.open() && r.editor().leaving());
    }
    for (const float density : {1.0f, 2.0f}) {
        // Fonts for denser pixels don't change the layout: "+" beside the salary stays where it is.
        Runner r(1920, 1080, host, density);
        const int before = r.document().state().settings.baseSalary;
        r.click(1870, 549);
        CHECK(r.document().state().settings.baseSalary > before);
    }
    std::filesystem::remove_all(folder);
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) {
    int w = 1920, h = 1080;
    float density = 1;
    boardeditor::Host host;
    std::string board;
    int i = 1;
    for (; i < argc && std::strncmp(argv[i], "--", 2) == 0; ++i) {
        const std::string arg = argv[i];
        if (arg == "--test") return test();
        if (arg == "--round" && i + 1 < argc) return makeRound(argv[i + 1]).empty(); // writes a board to try things on
        if (arg == "--csmm") host.limits = boardfile::Limits::csmm().withBigBoardFixes();
        else if (arg == "--size" && i + 1 < argc) std::sscanf(argv[++i], "%dx%d", &w, &h);
        else if (arg == "--density" && i + 1 < argc) density = std::strtof(argv[++i], nullptr);
        else if (arg == "--board" && i + 1 < argc) board = argv[++i];
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    host.play = [](const std::string&) { return std::string("This is only a preview."); };
    Runner r(w, h, host, density);
    if (!board.empty()) {
        const std::string error = r.document().open(board);
        if (!error.empty()) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        r.key(ImGuiKey_F);
    }
    for (; i < argc; ++i) {
        if (!r.step(argv[i])) {
            std::fprintf(stderr, "could not do %s\n", argv[i]);
            return 1;
        }
    }
    return 0;
}
