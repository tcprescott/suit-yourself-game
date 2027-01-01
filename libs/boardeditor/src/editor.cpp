#include "boardeditor/editor.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include "art.h"
#include "boardfile/edit.h"
#include "boardfile/shops.h"
#include "font_inter.h"

namespace boardeditor {

using boardfile::Board;
using boardfile::kNoSquare;
using boardfile::Severity;
using boardfile::Square;
using boardfile::SquareType;

namespace {

constexpr float kTile = 64;
constexpr int kStep = 32; // squares snap to half a tile
constexpr float kHeader = 92;
constexpr float kStrip = 42;
constexpr float kFooter = 64;
constexpr float kLeft = 300;
constexpr float kRight = 400;

constexpr ImU32 kPanel = IM_COL32(14, 22, 48, 235);
constexpr ImU32 kYellow = IM_COL32(255, 214, 40, 255);
constexpr ImU32 kRed = IM_COL32(232, 60, 50, 255);
constexpr ImU32 kFaint = IM_COL32(178, 194, 222, 255);

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }
ImVec2 operator-(ImVec2 a, ImVec2 b) { return {a.x - b.x, a.y - b.y}; }
ImVec2 operator*(ImVec2 a, float b) { return {a.x * b, a.y * b}; }
float length(ImVec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

struct Group {
    const char* name;
    std::vector<SquareType> types;
};

const std::vector<Group>& palette() {
    using T = SquareType;
    static const std::vector<Group> groups = {
        {"Main", {T::Property, T::Bank, T::Venture, T::VacantPlot}},
        {"Suits", {T::Spade, T::Heart, T::Diamond, T::Club, T::ChangeOfSuitSpade,
                   T::ChangeOfSuitHeart, T::ChangeOfSuitDiamond, T::ChangeOfSuitClub}},
        {"Special", {T::TakeABreak, T::Boon, T::Boom, T::Stockbroker, T::RollOn, T::Arcade,
                     T::Switch, T::Cannon, T::Event}},
        {"Travel", {T::BackStreetA, T::BackStreetB, T::BackStreetC, T::BackStreetD, T::BackStreetE,
                    T::OneWayAlleyDoorA, T::OneWayAlleyDoorB, T::OneWayAlleyDoorC,
                    T::OneWayAlleyDoorD, T::OneWayAlleyEnd, T::LiftStart, T::LiftEnd, T::Magmalice}},
    };
    return groups;
}

const char* typeName(SquareType t) {
    if (t == SquareType::Property) return "Shop";
    const char* name = boardfile::squareTypeName(t);
    return name ? name : "Unknown";
}

const char* typeHelp(SquareType t) {
    using T = SquareType;
    switch (t) {
    case T::Property: return "A shop that players can buy.";
    case T::Bank: return "Players start here, collect their salary and buy stocks.";
    case T::Venture: return "Draw a venture card.";
    case T::Spade: case T::Heart: case T::Diamond: case T::Club:
        return "Gives a suit, and a venture card. Players need all four to be promoted.";
    case T::ChangeOfSuitSpade: case T::ChangeOfSuitHeart: case T::ChangeOfSuitDiamond:
    case T::ChangeOfSuitClub:
        return "Gives the suit it shows, then changes to the next one.";
    case T::TakeABreak: return "The player's shops close for a day.";
    case T::Boon: return "The player earns commission on others' shops for a day.";
    case T::Boom: return "The player earns a large commission on others' shops for a day.";
    case T::Stockbroker: return "Buy stocks here.";
    case T::RollOn: return "Roll the die again.";
    case T::Arcade: return "Play an arcade game.";
    case T::Switch: return "Changes the board to its next layout.";
    case T::Cannon: return "Fires the player to another player's square.";
    case T::BackStreetA: case T::BackStreetB: case T::BackStreetC: case T::BackStreetD:
    case T::BackStreetE:
        return "Warps to another square when a player stops here.";
    case T::OneWayAlleyDoorA: case T::OneWayAlleyDoorB: case T::OneWayAlleyDoorC:
    case T::OneWayAlleyDoorD:
        return "The way into a one-way alley.";
    case T::OneWayAlleyEnd: return "Where a one-way alley comes out.";
    case T::LiftStart: return "Where a lift or Magmalice ride starts.";
    case T::LiftEnd: return "Where a lift arrives.";
    case T::Magmalice: return "Carries players from a ride's start.";
    case T::Event: return "Always plays the same venture card.";
    case T::VacantPlot: return "Empty land. Its owner chooses what to build.";
    }
    return "";
}

std::string fileNameFor(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (c < 0x80 && std::isalnum(c)) {
            out += static_cast<char>(c);
        } else if (!out.empty() && out.back() != '_') {
            out += '_';
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "board" : out.substr(0, 40);
}

std::filesystem::path toPath(const std::string& s) {
#ifdef __cpp_char8_t
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}
std::string toUtf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

} // namespace

class Editor::Impl {
public:
    explicit Impl(Host host) : host_(std::move(host)) { doc_.setLimits(host_.limits); }

    void loadFonts(float scale) {
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        if (atlas->Fonts.empty()) atlas->AddFontDefault(); // stays the program's own font
        const auto add = [&](float size) {
            return atlas->AddFontFromMemoryCompressedTTF(
                kInter_compressed_data, static_cast<int>(kInter_compressed_size),
                std::max(8.0f, std::round(size * scale)), nullptr,
                atlas->GetGlyphRangesDefault());
        };
        fonts_.small = add(19);
        fonts_.normal = add(23);
        fonts_.large = add(46);
        fontScale_ = scale;
    }

    bool draw();
    void askToLeave() { leave(After::Leave); }
    bool leaving() const { return !open_ || (after_ == After::Leave && asking_); }
    Document doc_;

private:
    enum class Tool { Select, Place, Link, Target };
    enum class Drag { None, Pan, Move, Box, Link };
    enum class After { None, New, Open, Leave };

    // Layout
    void header(ImVec2 a, ImVec2 b);
    void strip(ImVec2 a, ImVec2 b);
    void footer(ImVec2 a, ImVec2 b);
    void palettePanel();
    void canvas(ImVec2 a, ImVec2 b);
    void drawBoard(ImDrawList* dl, ImVec2 a, ImVec2 b);
    void drawLinks(ImDrawList* dl);
    void squarePanel();
    void shopFields();
    void targetFields();
    void pathFields();
    void boardPanel();
    void popups();
    void keys();
    void handleCanvas(ImVec2 a, ImVec2 b);

    // Widgets
    bool glossyButton(const char* label, ImVec2 size, art::Look look, bool enabled = true);
    bool number(const char* label, int& value, int min, int max, int step);
    void heading(const char* text);
    void beginPanel(const char* id, ImVec2 pos, ImVec2 size);
    void endPanel();
    float px(float v) const { return v * u_; }

    // View
    ImVec2 toScreen(ImVec2 board) const { return middle_ + (board - camera_) * zoom_; }
    ImVec2 toBoard(ImVec2 screen) const { return camera_ + (screen - middle_) * (1 / zoom_); }
    ImVec2 center(int i) const {
        const Square& s = doc_.square(i);
        return {s.x + kTile / 2, s.y + kTile / 2};
    }
    int squareAt(ImVec2 screen) const;
    std::optional<ImVec2> freeSpot(ImVec2 board) const;
    void fit();
    bool showsLayouts() const {
        const auto& squares = doc_.board().squares;
        return doc_.state().layouts.size() > 1 ||
               std::any_of(squares.begin(), squares.end(),
                           [](const Square& s) { return s.type == SquareType::Switch; });
    }
    bool selected(int i) const {
        return std::find(selection_.begin(), selection_.end(), i) != selection_.end();
    }
    void keepSelectionValid();
    // Changes the selected squares in every layout.
    void edit(const char* name, const std::function<void(Square&)>& f);

    // Files
    bool save();
    void leave(After what); // asks about unsaved changes first
    void go(After what);
    void say(std::string message, bool bad = false) {
        message_ = std::move(message);
        messageBad_ = bad;
        messageUntil_ = ImGui::GetTime() + (bad ? 8 : 4);
    }

    Host host_;
    art::Fonts fonts_;
    float fontScale_ = 0;
    float u_ = 1; // pixels per unit of the 1920x1080 design

    ImVec2 camera_{32, 32}, middle_{};
    float zoom_ = 1;
    bool fitNext_ = true;
    Tool tool_ = Tool::Select;
    SquareType placeType_ = SquareType::Property;
    std::vector<int> selection_;
    int hover_ = -1;
    bool overCanvas_ = false;
    Drag drag_ = Drag::None;
    ImVec2 dragStart_{}; // on the board
    ImVec2 cameraStart_{};
    int linkFrom_ = -1;
    std::string help_;
    std::string message_;
    bool messageBad_ = false;
    double messageUntil_ = 0;
    After after_ = After::None;
    const char* popup_ = nullptr;
    std::vector<BoardEntry> entries_;
    bool open_ = true;
    bool asking_ = false; // the question about unsaved changes is on the screen
};

// ---------------------------------------------------------------- widgets

bool Editor::Impl::glossyButton(const char* label, ImVec2 size, art::Look look, bool enabled) {
    ImGui::PushID(label);
    if (!enabled) ImGui::BeginDisabled();
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton("##b", size);
    const bool hovered = ImGui::IsItemHovered();
    const float down = ImGui::IsItemActive() ? px(2) : 0;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 from{a.x, a.y + down};
    const ImVec2 to{a.x + size.x, a.y + size.y + down};
    if (!enabled) {
        look = art::Look::Off;
    } else if (hovered && look == art::Look::Blue) {
        look = art::Look::Gold;
    }
    art::glossy(dl, from, to, px(9), look);
    const float text = std::min(size.y * 0.46f, px(26));
    const char* end = ImGui::FindRenderedTextEnd(label);
    art::centered(dl, fonts_.normal, text, (from + to) * 0.5f, std::string(label, end).c_str(),
                  enabled ? art::kWhite : IM_COL32(215, 222, 232, 255), px(2));
    if (!enabled) ImGui::EndDisabled();
    ImGui::PopID();
    return pressed;
}

bool Editor::Impl::number(const char* label, int& value, int min, int max, int step) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(px(178));
    ImGui::SetNextItemWidth(-1);
    const bool changed = ImGui::InputInt("##n", &value, step, step * 10);
    if (changed) value = std::clamp(value, min, max);
    if (ImGui::IsItemDeactivated()) doc_.endStep();
    ImGui::PopID();
    return changed;
}

void Editor::Impl::heading(const char* text) {
    ImGui::Dummy({0, px(4)});
    const ImVec2 a = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilledMultiColor(a, {a.x + width, a.y + px(30)}, IM_COL32(60, 92, 190, 255),
                                IM_COL32(60, 92, 190, 0), IM_COL32(60, 92, 190, 0),
                                IM_COL32(60, 92, 190, 255));
    art::text(dl, fonts_.normal, px(20), {a.x + px(8), a.y + px(4)}, text, art::kWhite, px(1.2f));
    ImGui::Dummy({width, px(32)});
}

void Editor::Impl::beginPanel(const char* id, ImVec2 pos, ImVec2 size) {
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, kPanel);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, px(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(14), px(12)});
    ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding);
}

void Editor::Impl::endPanel() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------- frame

bool Editor::Impl::draw() {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    const ImVec2 a = view->Pos;
    const ImVec2 b = a + view->Size;
    u_ = std::min(view->Size.x / 1920, view->Size.y / 1080);
    help_.clear();
    keepSelectionValid();

    ImGuiStyle& style = ImGui::GetStyle();
    const ImGuiStyle old = style;
    const float oldGlobal = ImGui::GetIO().FontGlobalScale;
    // The font may be for another size: denser pixels, or a window being resized.
    ImGui::GetIO().FontGlobalScale = u_ / fontScale_;
    ImGui::PushFont(fonts_.normal); // after the scale, which it uses
    style = ImGuiStyle();
    ImGui::StyleColorsDark();
    style.WindowPadding = {0, 0};
    style.WindowBorderSize = 0;
    style.ChildBorderSize = 0;
    style.FramePadding = {px(9), px(6)};
    style.ItemSpacing = {px(8), px(8)};
    style.ItemInnerSpacing = {px(6), px(6)};
    style.FrameRounding = px(7);
    style.PopupRounding = px(10);
    style.ScrollbarSize = px(14);
    style.ScrollbarRounding = px(7);
    style.GrabRounding = px(7);
    const auto color = [&](ImGuiCol c, ImU32 v) {
        style.Colors[c] = ImGui::ColorConvertU32ToFloat4(v);
    };
    color(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 0));
    color(ImGuiCol_PopupBg, IM_COL32(18, 28, 60, 255));
    color(ImGuiCol_FrameBg, IM_COL32(44, 60, 112, 255));
    color(ImGuiCol_FrameBgHovered, IM_COL32(58, 80, 146, 255));
    color(ImGuiCol_FrameBgActive, IM_COL32(66, 92, 168, 255));
    color(ImGuiCol_Button, IM_COL32(24, 126, 196, 255));
    color(ImGuiCol_ButtonHovered, IM_COL32(40, 160, 226, 255));
    color(ImGuiCol_ButtonActive, IM_COL32(18, 100, 160, 255));
    color(ImGuiCol_Header, IM_COL32(24, 126, 196, 200));
    color(ImGuiCol_HeaderHovered, IM_COL32(40, 160, 226, 220));
    color(ImGuiCol_HeaderActive, IM_COL32(18, 100, 160, 255));
    color(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    color(ImGuiCol_CheckMark, kYellow);
    color(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 6, 24, 150));

    ImGui::SetNextWindowPos(a);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::Begin("Board editor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    // Whole pixels and one solid color underneath, or the program's own picture
    // would show through between the parts.
    ImGui::GetWindowDrawList()->AddRectFilled(a, b, IM_COL32(6, 10, 24, 255));
    const float headerEnd = std::round(a.y + px(kHeader));
    const float top = std::round(a.y + px(kHeader + kStrip));
    const float bottom = std::round(b.y - px(kFooter));
    keys();
    canvas({a.x, top}, {b.x, bottom});
    const float gap = px(14);
    beginPanel("palette", {a.x + gap, top + gap}, {px(kLeft), bottom - top - 2 * gap});
    palettePanel();
    endPanel();
    beginPanel("details", {b.x - gap - px(kRight), top + gap}, {px(kRight), bottom - top - 2 * gap});
    if (selection_.empty()) {
        boardPanel();
    } else {
        squarePanel();
    }
    endPanel();
    header(a, {b.x, headerEnd});
    strip({a.x, headerEnd}, {b.x, top});
    footer({a.x, bottom}, b);
    popups();
    ImGui::End();

    style = old;
    ImGui::GetIO().FontGlobalScale = oldGlobal;
    ImGui::PopFont();
    return open_;
}

void Editor::Impl::header(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    art::gradientBox(dl, a, b, 0, IM_COL32(226, 232, 250, 255), IM_COL32(250, 252, 255, 255));
    dl->AddRectFilled({a.x, b.y - px(6)}, b, IM_COL32(64, 190, 130, 255));

    // The title bar with its checkered end.
    const ImVec2 p{a.x + px(64), a.y + px(22)};
    const ImVec2 q{a.x + px(610), a.y + px(70)};
    dl->AddRectFilled({p.x, p.y + px(3)}, {q.x, q.y + px(3)}, IM_COL32(0, 0, 0, 60), px(24));
    art::gradientBox(dl, p, q, px(24), IM_COL32(52, 196, 140, 255), IM_COL32(12, 128, 92, 255));
    dl->PushClipRect(p, {q.x - px(20), q.y}, true);
    for (int i = 0; i < 26; ++i) {
        for (int k = 0; k < 4; ++k) {
            const ImVec2 m{p.x + px(230 + 12.0f * static_cast<float>(i)),
                           p.y + px(6 + 12.0f * static_cast<float>(k))};
            if ((i + k) % 2) continue;
            const ImU32 c = IM_COL32(0, 84, 62, (i < 21 ? i : (26 - i) * 4) * 4);
            dl->AddQuadFilled({m.x, m.y - px(11)}, {m.x + px(11), m.y}, {m.x, m.y + px(11)},
                              {m.x - px(11), m.y}, c);
        }
    }
    dl->PopClipRect();
    Square badge;
    badge.type = SquareType::Bank;
    art::square(dl, fonts_, {a.x + px(24), a.y + px(10)}, px(66), badge);
    art::text(dl, fonts_.large, px(32), {a.x + px(106), a.y + px(26)}, "Board Editor", art::kWhite,
              px(2.4f));

    // Buttons, from the right.
    const float height = px(52);
    float x = b.x - px(24);
    const auto button = [&](const char* label, float width, art::Look look, bool enabled = true) {
        x -= px(width);
        ImGui::SetCursorScreenPos({x, a.y + px(16)});
        x -= px(10);
        return glossyButton(label, {px(width), height}, look, enabled);
    };
    if (button("Exit", 96, art::Look::Blue)) leave(After::Leave);
    if (host_.play && button("Test play", 170, art::Look::Orange,
                             !boardfile::hasErrors(doc_.issues()))) {
        if (save()) {
            const std::string error = host_.play(doc_.path());
            if (error.empty()) {
                say("Test match started.");
            } else {
                say(error, true);
            }
        }
    }
    if (button("Save", 110, art::Look::Blue, doc_.unsaved() || doc_.path().empty())) save();
    if (button("Open", 110, art::Look::Blue)) leave(After::Open);
    if (button("New", 100, art::Look::Blue)) leave(After::New);
    x -= px(14);
    if (button("Redo", 104, art::Look::Blue, doc_.canRedo())) doc_.redo();
    if (button("Undo", 104, art::Look::Blue, doc_.canUndo())) doc_.undo();

    // The board's name.
    std::string name = boardfile::textFor(doc_.state().settings.name, "en");
    if (doc_.unsaved()) name += " *";
    const float left = a.x + px(640);
    dl->PushClipRect({left, a.y}, {x, b.y}, true);
    art::text(dl, fonts_.large, px(28), {left, a.y + px(28)}, name.c_str(), art::kInk);
    dl->PopClipRect();
}

void Editor::Impl::strip(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, IM_COL32(6, 10, 24, 235));
    std::string text = help_;
    ImU32 color = art::kWhite;
    if (text.empty() && ImGui::GetTime() < messageUntil_) {
        text = message_;
        color = messageBad_ ? IM_COL32(255, 150, 130, 255) : IM_COL32(170, 255, 190, 255);
    }
    if (text.empty()) {
        switch (tool_) {
        case Tool::Place:
            text = std::string("Click the board to place squares: ") + typeName(placeType_) + ". " +
                   typeHelp(placeType_);
            break;
        case Tool::Link:
            text = "Drag from one square to another to connect them, or to break their connection. "
                   "Hold Shift for one direction only.";
            break;
        case Tool::Target:
            text = "Click the square that this one leads to.";
            break;
        case Tool::Select:
            text = selection_.empty()
                       ? "Pick a square on the left, then click the board to place it. Squares next to "
                         "each other connect by themselves."
                       : "Drag to move. Squares next to each other connect by themselves.";
        }
    }
    art::text(dl, fonts_.normal, px(23), {a.x + px(30), a.y + px(8)}, text.c_str(), color);
}

void Editor::Impl::footer(ImVec2 a, ImVec2 b) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    art::gradientBox(dl, a, b, 0, IM_COL32(244, 248, 255, 255), IM_COL32(214, 224, 244, 255));
    dl->AddRectFilled(a, {b.x, a.y + px(5)}, IM_COL32(64, 190, 130, 255));
    float x = a.x + px(24);
    const float y = a.y + px(16);
    const auto hint = [&](const char* key, const char* what) {
        const float size = px(18);
        const float k = fonts_.small->CalcTextSizeA(size, FLT_MAX, 0, key).x + px(16);
        const float w = fonts_.small->CalcTextSizeA(size, FLT_MAX, 0, what).x;
        dl->AddRectFilled({x, y}, {x + k + w + px(28), y + px(36)}, IM_COL32(150, 170, 200, 255),
                          px(18));
        art::gradientBox(dl, {x + px(8), y + px(5)}, {x + px(8) + k, y + px(31)}, px(5),
                         IM_COL32(255, 255, 255, 255), IM_COL32(208, 214, 224, 255));
        art::centered(dl, fonts_.small, size, {x + px(8) + k / 2, y + px(18)}, key, art::kInk);
        art::text(dl, fonts_.small, size, {x + k + px(15), y + px(8)}, what, art::kWhite, px(1.6f));
        x += k + w + px(38);
    };
    hint("Right-drag", "Move the view");
    hint("Wheel", "Zoom");
    hint("F", "Show all");
    if (tool_ != Tool::Select) {
        hint("Esc", "Stop");
    } else if (!selection_.empty()) {
        hint("Del", "Remove");
        hint("Ctrl D", "Copy");
        hint("Esc", "Deselect");
    } else {
        hint("Drag", "Select several");
    }

    // Problems.
    int errors = 0, warnings = 0;
    for (const boardfile::Issue& i : doc_.issues()) {
        errors += i.severity == Severity::Error;
        warnings += i.severity == Severity::Warning;
    }
    char text[64];
    if (errors + warnings == 0) {
        std::snprintf(text, sizeof text, "Ready to play");
    } else if (errors && !warnings) {
        std::snprintf(text, sizeof text, "%d to fix", errors);
    } else if (errors) {
        std::snprintf(text, sizeof text, "%d to fix, %d to check", errors, warnings);
    } else {
        std::snprintf(text, sizeof text, "%d to check", warnings);
    }
    const float width = px(280);
    ImGui::SetCursorScreenPos({b.x - px(24) - width, a.y + px(12)});
    if (glossyButton(text, {width, px(44)},
                     errors     ? art::Look::Orange
                     : warnings ? art::Look::Gold
                                : art::Look::Blue)) {
        popup_ = "Problems";
    }
    char count[32];
    std::snprintf(count, sizeof count, "%d of %d squares", doc_.count(),
                  static_cast<int>(host_.limits.squares));
    const float w = fonts_.normal->CalcTextSizeA(px(21), FLT_MAX, 0, count).x;
    art::text(dl, fonts_.normal, px(21), {b.x - px(48) - width - w, a.y + px(22)}, count,
              doc_.count() > static_cast<int>(host_.limits.squares) ? kRed : art::kInk);
}

// ---------------------------------------------------------------- left panel

void Editor::Impl::palettePanel() {
    const float full = ImGui::GetContentRegionAvail().x;
    const float half = (full - px(8)) / 2;
    if (glossyButton("Select", {half, px(46)},
                     tool_ == Tool::Select ? art::Look::Gold : art::Look::Blue)) {
        tool_ = Tool::Select;
    }
    ImGui::SameLine();
    if (glossyButton("Connect", {half, px(46)},
                     tool_ == Tool::Link ? art::Look::Gold : art::Look::Blue)) {
        tool_ = Tool::Link;
        selection_.clear();
    }

    constexpr int kColumns = 5;
    const float gap = px(9);
    const float size = (full - gap * (kColumns - 1)) / kColumns;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const Group& group : palette()) {
        heading(group.name);
        int column = 0;
        for (SquareType type : group.types) {
            if (type == SquareType::Event && !host_.limits.eventSquares) continue;
            if (column) ImGui::SameLine(0, gap);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushID(static_cast<int>(type));
            if (ImGui::InvisibleButton("##type", {size, size + px(5)})) {
                tool_ = Tool::Place;
                placeType_ = type;
                selection_.clear();
            }
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            const bool chosen = tool_ == Tool::Place && placeType_ == type;
            if (chosen || hovered) {
                const float e = px(4);
                dl->AddRectFilled({at.x - e, at.y - e}, {at.x + size + e, at.y + size + e},
                                  chosen ? kYellow : IM_COL32(255, 255, 255, 110), px(10));
            }
            Square sample;
            sample.type = type;
            sample.value = 200;
            sample.price = static_cast<std::uint16_t>(usualPrice(200));
            art::square(dl, fonts_, at, size, sample);
            if (hovered) help_ = std::string(typeName(type)) + ": " + typeHelp(type);
            column = (column + 1) % kColumns;
        }
    }
}

// ---------------------------------------------------------------- the board

int Editor::Impl::squareAt(ImVec2 screen) const {
    const ImVec2 p = toBoard(screen);
    for (int i = doc_.count() - 1; i >= 0; --i) {
        const Square& s = doc_.square(i);
        if (p.x >= s.x && p.y >= s.y && p.x < s.x + kTile && p.y < s.y + kTile) return i;
    }
    return -1;
}

// Where a new square would go if clicked here, unless that overlaps another.
std::optional<ImVec2> Editor::Impl::freeSpot(ImVec2 p) const {
    const auto snap = [](float v) {
        return std::round((v - kTile / 2) / static_cast<float>(kStep)) * static_cast<float>(kStep);
    };
    const auto free = [&](ImVec2 at) {
        for (const Square& s : doc_.board().squares)
            if (std::abs(s.x - at.x) < kTile && std::abs(s.y - at.y) < kTile) return false;
        return true;
    };
    const ImVec2 at{snap(p.x), snap(p.y)};
    if (free(at)) return at;
    // Half a tile is easy to miss, so look at the places around it.
    std::optional<ImVec2> best;
    float nearest = kTile * 0.8f;
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            const ImVec2 near = at + ImVec2(static_cast<float>(dx * kStep), static_cast<float>(dy * kStep));
            const float d = length(near + ImVec2(kTile / 2, kTile / 2) - p);
            if (d < nearest && free(near)) {
                nearest = d;
                best = near;
            }
        }
    }
    return best;
}

void Editor::Impl::fit() {
    ImVec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f};
    for (const Square& s : doc_.board().squares) {
        low = {std::min(low.x, static_cast<float>(s.x)), std::min(low.y, static_cast<float>(s.y))};
        high = {std::max(high.x, s.x + kTile), std::max(high.y, s.y + kTile)};
    }
    const float tabs = showsLayouts() ? 50.0f : 0.0f;
    const ImVec2 room{px(1920 - kLeft - kRight - 130),
                      px(1080 - kHeader - kStrip - kFooter - 90 - tabs)};
    zoom_ = std::clamp(std::min(room.x / (high.x - low.x), room.y / (high.y - low.y)), 0.2f * u_,
                       1.5f * u_);
    camera_ = (low + high) * 0.5f - ImVec2(0, px(tabs / 2) / zoom_);
}

void Editor::Impl::keepSelectionValid() {
    selection_.erase(std::remove_if(selection_.begin(), selection_.end(),
                                    [&](int i) { return i >= doc_.count(); }),
                     selection_.end());
    if (selection_.empty() && tool_ == Tool::Target) tool_ = Tool::Select;
}

void Editor::Impl::canvas(ImVec2 a, ImVec2 b) {
    middle_ = {(a.x + px(kLeft) + b.x - px(kRight)) / 2, (a.y + b.y) / 2};
    if (fitNext_) {
        fit();
        fitNext_ = false;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetCursorScreenPos(a);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("canvas", b - a,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    handleCanvas(a, b);
    dl->PushClipRect(a, b, true);
    drawBoard(dl, a, b);
    dl->PopClipRect();
}

void Editor::Impl::handleCanvas(ImVec2, ImVec2) {
    const ImGuiIO& io = ImGui::GetIO();
    overCanvas_ = ImGui::IsItemHovered();
    const bool pressed = ImGui::IsItemActivated();
    const ImVec2 mouse = io.MousePos;
    const ImVec2 at = toBoard(mouse);
    hover_ = overCanvas_ ? squareAt(mouse) : -1;

    if (overCanvas_ && io.MouseWheel != 0) {
        zoom_ = std::clamp(zoom_ * std::pow(1.15f, io.MouseWheel), 0.15f * u_, 3 * u_);
        camera_ = camera_ + (at - toBoard(mouse)); // keep what is under the mouse there
    }

    if (drag_ == Drag::None && pressed) {
        dragStart_ = at;
        cameraStart_ = camera_;
        const bool left = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        if (!left) {
            drag_ = Drag::Pan;
        } else if (tool_ == Tool::Place) {
            if (const auto spot = freeSpot(at)) {
                const int added = doc_.add(placeType_, static_cast<int>(spot->x), static_cast<int>(spot->y));
                if (added < 0) say("A board can't have more than 128 squares.", true);
            } else if (hover_ >= 0) {
                doc_.setType({hover_}, placeType_);
            }
        } else if (tool_ == Tool::Target) {
            if (hover_ >= 0) {
                const auto target = static_cast<std::uint8_t>(hover_);
                edit("", [&](Square& s) { s.param = target; });
                tool_ = Tool::Select;
            }
        } else if (tool_ == Tool::Link) {
            if (hover_ >= 0) {
                drag_ = Drag::Link;
                linkFrom_ = hover_;
            }
        } else if (hover_ >= 0) {
            const bool more = io.KeyShift || io.KeyCtrl;
            if (more && selected(hover_)) {
                selection_.erase(std::find(selection_.begin(), selection_.end(), hover_));
            } else {
                if (!more && !selected(hover_)) selection_.clear();
                if (!selected(hover_)) selection_.push_back(hover_);
                doc_.beginMove(selection_);
                drag_ = Drag::Move;
            }
        } else {
            if (!io.KeyShift && !io.KeyCtrl) selection_.clear();
            drag_ = Drag::Box;
        }
    }

    switch (drag_) {
    case Drag::Pan: {
        // Measured from the camera at the start, so rounding doesn't add up.
        const ImVec2 moved = (io.MousePos - (middle_ + (dragStart_ - cameraStart_) * zoom_)) * (1 / zoom_);
        camera_ = cameraStart_ - moved;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
            drag_ = Drag::None;
        break;
    }
    case Drag::Move: {
        const ImVec2 moved = at - dragStart_;
        const int step = io.KeyAlt ? 1 : kStep;
        const auto snap = [&](float v) {
            return static_cast<int>(std::round(v / static_cast<float>(step))) * step;
        };
        if (doc_.moving()) doc_.moveBy(snap(moved.x), snap(moved.y));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            doc_.endMove();
            drag_ = Drag::None;
        }
        break;
    }
    case Drag::Box:
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const ImVec2 low{std::min(at.x, dragStart_.x), std::min(at.y, dragStart_.y)};
            const ImVec2 high{std::max(at.x, dragStart_.x), std::max(at.y, dragStart_.y)};
            for (int i = 0; i < doc_.count(); ++i) {
                const Square& s = doc_.square(i);
                if (s.x < high.x && s.y < high.y && s.x + kTile > low.x && s.y + kTile > low.y &&
                    length(high - low) > 8 && !selected(i)) {
                    selection_.push_back(i);
                }
            }
            drag_ = Drag::None;
        }
        break;
    case Drag::Link:
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            if (hover_ >= 0 && hover_ != linkFrom_) doc_.toggleLink(linkFrom_, hover_, io.KeyShift);
            drag_ = Drag::None;
        }
        break;
    case Drag::None:
        break;
    }
}

void Editor::Impl::drawLinks(ImDrawList* dl) {
    const Board& b = doc_.board();
    const int count = doc_.count();
    const float thick = std::max(1.5f, 5 * zoom_);
    const auto arrowHead = [&](ImVec2 tip, ImVec2 dir, float size, ImU32 c) {
        const ImVec2 side{-dir.y, dir.x};
        dl->AddTriangleFilled(tip, tip - dir * size + side * (size * 0.62f),
                              tip - dir * size - side * (size * 0.62f), c);
    };
    for (int i = 0; i < count; ++i) {
        for (int k = i + 1; k < count; ++k) {
            const bool there = isLinked(b, i, k);
            const bool back = isLinked(b, k, i);
            if (!there && !back) continue;
            const bool focus = selected(i) || selected(k) || hover_ == i || hover_ == k;
            const ImU32 color = focus ? kYellow : art::kWhite;
            ImVec2 p = toScreen(center(i));
            ImVec2 q = toScreen(center(k));
            if (!there) std::swap(p, q); // so a single arrow points at q
            const ImVec2 line = q - p;
            const float distance = std::max(1.0f, length(line));
            const ImVec2 dir = line * (1 / distance);
            const ImVec2 mid = (p + q) * 0.5f;
            // Squares that touch get a small bridge over the gap, others a line.
            const float reach = distance <= 100 * zoom_ ? 9 * zoom_ : distance / 2 - 22 * zoom_;
            const ImVec2 from = mid - dir * reach;
            const ImVec2 to = mid + dir * reach;
            dl->AddLine(from, to, IM_COL32(10, 20, 40, 200), thick + std::max(1.5f, 3 * zoom_));
            dl->AddLine(from, to, color, thick);
            if (there != back) {
                arrowHead(to + dir * (9 * zoom_), dir, 19 * zoom_, IM_COL32(10, 20, 40, 220));
                arrowHead(to + dir * (6 * zoom_), dir, 13 * zoom_, color);
            }
        }
    }
    // Where warps, lifts and alleys lead.
    for (int i = 0; i < count; ++i) {
        const Square& s = doc_.square(i);
        if (!boardfile::paramIsSquare(s.type) || s.param >= count || s.param == i ||
            s.type == SquareType::OneWayAlleyEnd || s.type == SquareType::LiftEnd ||
            s.type == SquareType::Magmalice) {
            continue;
        }
        const bool focus = selected(i) || hover_ == i || selected(s.param);
        const ImU32 color = focus ? IM_COL32(214, 150, 255, 255) : IM_COL32(190, 130, 255, 130);
        const ImVec2 p = toScreen(center(i));
        const ImVec2 q = toScreen(center(s.param));
        const ImVec2 line = q - p;
        const ImVec2 bend = ImVec2(-line.y, line.x) * 0.22f;
        const ImVec2 c1 = p + line * 0.3f + bend;
        const ImVec2 c2 = p + line * 0.7f + bend;
        dl->AddBezierCubic(p, c1, c2, q, color, std::max(1.5f, 3.5f * zoom_));
        const ImVec2 end = q - c2;
        arrowHead(q, end * (1 / std::max(1.0f, length(end))), 16 * zoom_, color);
    }
}

void Editor::Impl::drawBoard(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    dl->AddRectFilledMultiColor(a, b, IM_COL32(34, 92, 150, 255), IM_COL32(34, 92, 150, 255),
                                IM_COL32(20, 122, 128, 255), IM_COL32(20, 122, 128, 255));
    // One faint cell per square, on the grid that squares snap to.
    float cell = kTile * zoom_;
    while (cell < px(24)) cell *= 2;
    const ImVec2 origin = toScreen({0, 0});
    const auto first = [&](float from, float o) { return from + std::fmod(std::fmod(o - from, cell) + cell, cell); };
    for (float x = first(a.x, origin.x); x < b.x; x += cell)
        dl->AddLine({x, a.y}, {x, b.y}, IM_COL32(255, 255, 255, 22), 1);
    for (float y = first(a.y, origin.y); y < b.y; y += cell)
        dl->AddLine({a.x, y}, {b.x, y}, IM_COL32(255, 255, 255, 22), 1);

    const float size = kTile * zoom_;
    std::vector<int> bad(doc_.count());
    for (const boardfile::Issue& i : doc_.issues()) {
        if (i.square < 0 || i.square >= doc_.count()) continue;
        if (i.layout >= 0 && i.layout != doc_.layout()) continue;
        if (i.severity == Severity::Error) bad[i.square] = 2;
        if (i.severity == Severity::Warning) bad[i.square] = std::max(bad[i.square], 1);
    }
    for (int i = 0; i < doc_.count(); ++i) {
        const Square& s = doc_.square(i);
        const ImVec2 at = toScreen({static_cast<float>(s.x), static_cast<float>(s.y)});
        if (at.x > b.x || at.y > b.y || at.x + size < a.x || at.y + size < a.y) continue;
        const bool focus = selected(i) || (hover_ == i && drag_ != Drag::Box) || linkFrom_ == i;
        if (focus && (selected(i) || hover_ == i || drag_ == Drag::Link)) {
            const float e = std::max(2.0f, 4 * zoom_);
            dl->AddRectFilled({at.x - e, at.y - e}, {at.x + size + e, at.y + size + e},
                              selected(i) ? kYellow : IM_COL32(255, 255, 255, 170), 10 * zoom_);
        }
        art::square(dl, fonts_, at, size, s);
    }
    drawLinks(dl);
    for (int i = 0; i < doc_.count(); ++i) {
        const Square& s = doc_.square(i);
        const ImVec2 at = toScreen({static_cast<float>(s.x), static_cast<float>(s.y)});
        if (i == 0 && size > px(20)) {
            const ImVec2 tag{at.x + size / 2, at.y + size - 3 * zoom_};
            dl->AddRectFilled({tag.x - 24 * zoom_, tag.y - 8 * zoom_}, {tag.x + 24 * zoom_, tag.y + 8 * zoom_},
                              kRed, 8 * zoom_);
            art::centered(dl, fonts_.normal, 12 * zoom_, tag, "START");
        }
        if (bad[i]) {
            const ImVec2 m{at.x + size - 8 * zoom_, at.y + 8 * zoom_};
            dl->AddCircleFilled(m, 11 * zoom_, art::kWhite);
            dl->AddCircleFilled(m, 9 * zoom_, bad[i] == 2 ? kRed : IM_COL32(240, 150, 20, 255));
            art::centered(dl, fonts_.normal, 15 * zoom_, m, "!");
        }
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (tool_ == Tool::Place && overCanvas_ && drag_ == Drag::None) {
        if (const auto spot = freeSpot(toBoard(mouse))) {
            const ImVec2 at = toScreen(*spot);
            const int from = dl->VtxBuffer.Size;
            Square ghost;
            ghost.type = placeType_;
            ghost.value = 200;
            ghost.price = static_cast<std::uint16_t>(usualPrice(200));
            art::square(dl, fonts_, at, size, ghost);
            for (int i = from; i < dl->VtxBuffer.Size; ++i)
                dl->VtxBuffer[i].col = art::fade(dl->VtxBuffer[i].col, 0.6f);
            dl->AddRect(at, {at.x + size, at.y + size}, kYellow, 7 * zoom_, 0, std::max(1.5f, 2 * zoom_));
        }
    }
    if (drag_ == Drag::Box) {
        const ImVec2 p = toScreen(dragStart_);
        const ImVec2 low{std::min(p.x, mouse.x), std::min(p.y, mouse.y)};
        const ImVec2 high{std::max(p.x, mouse.x), std::max(p.y, mouse.y)};
        dl->AddRectFilled(low, high, IM_COL32(255, 214, 40, 40));
        dl->AddRect(low, high, kYellow, 0, 0, px(2));
    }
    if (drag_ == Drag::Link) {
        const ImVec2 p = toScreen(center(linkFrom_));
        dl->AddLine(p, mouse, IM_COL32(10, 20, 40, 220), px(9));
        dl->AddLine(p, mouse, kYellow, px(5));
    }

    const int layouts = static_cast<int>(doc_.state().layouts.size());
    if (showsLayouts()) {
        float x = a.x + px(kLeft + 34);
        for (int i = 0; i < layouts; ++i) {
            char label[24];
            std::snprintf(label, sizeof label, "Layout %d", i + 1);
            ImGui::SetCursorScreenPos({x, a.y + px(16)});
            if (glossyButton(label, {px(120), px(40)},
                             i == doc_.layout() ? art::Look::Gold : art::Look::Blue)) {
                doc_.setLayout(i);
            }
            x += px(128);
        }
        ImGui::SetCursorScreenPos({x, a.y + px(16)});
        if (glossyButton("+##layout", {px(44), px(40)}, art::Look::Blue,
                         layouts < static_cast<int>(host_.limits.layouts))) {
            doc_.addLayout();
        }
        if (ImGui::IsItemHovered())
            help_ = "Adds a layout that switch squares change the board to. It starts as a copy.";
        if (layouts > 1) {
            ImGui::SetCursorScreenPos({x + px(52), a.y + px(16)});
            if (glossyButton("-##layout", {px(44), px(40)}, art::Look::Blue)) doc_.removeLayout();
            if (ImGui::IsItemHovered()) help_ = "Removes this layout.";
        }
    }
}

// ---------------------------------------------------------------- right panel

void Editor::Impl::edit(const char* name, const std::function<void(Square&)>& f) {
    doc_.change(name, [&](State& s) {
        for (Board& b : s.layouts)
            for (int i : selection_) f(b.squares[i]);
    });
}

void Editor::Impl::squarePanel() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Square first = doc_.square(selection_.front());
    const bool sameType = std::all_of(selection_.begin(), selection_.end(), [&](int i) {
        return doc_.square(i).type == first.type;
    });
    const ImVec2 at = ImGui::GetCursorScreenPos();
    art::square(dl, fonts_, at, px(72), first);
    char title[48];
    if (selection_.size() == 1) {
        std::snprintf(title, sizeof title, "Square %d", selection_.front());
    } else {
        std::snprintf(title, sizeof title, "%d squares", static_cast<int>(selection_.size()));
    }
    art::text(dl, fonts_.large, px(28), {at.x + px(88), at.y + px(2)}, title, art::kWhite, px(1.6f));
    ImGui::SetCursorScreenPos({at.x + px(88), at.y + px(38)});
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##type", sameType ? typeName(first.type) : "Different kinds",
                          ImGuiComboFlags_HeightLargest)) {
        for (const Group& group : palette()) {
            for (SquareType type : group.types) {
                if (type == SquareType::Event && !host_.limits.eventSquares) continue;
                if (ImGui::Selectable(typeName(type), sameType && type == first.type))
                    doc_.setType(selection_, type);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::Dummy({0, px(2)});

    const bool districts = std::all_of(selection_.begin(), selection_.end(),
                                       [&](int i) { return doc_.square(i).hasDistrict(); });
    if (districts) {
        heading("District");
        const float gap = px(8);
        const float size = (ImGui::GetContentRegionAvail().x - 5 * gap) / 6;
        for (int d = 0; d < 12; ++d) {
            if (d % 6) ImGui::SameLine(0, gap);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::PushID(d);
            if (ImGui::InvisibleButton("##d", {size, px(38)})) {
                doc_.endStep();
                edit("", [&](Square& s) { s.param = static_cast<std::uint8_t>(d); });
            }
            ImGui::PopID();
            if (first.param == d || ImGui::IsItemHovered()) {
                dl->AddRectFilled({p.x - px(3), p.y - px(3)}, {p.x + size + px(3), p.y + px(41)},
                                  first.param == d ? kYellow : IM_COL32(255, 255, 255, 120), px(9));
            }
            const ImU32 c = art::districtColor(d);
            art::gradientBox(dl, p, {p.x + size, p.y + px(38)}, px(7), art::mix(c, art::kWhite, 0.2f),
                             art::mix(c, art::kInk, 0.2f));
            const char name[] = {static_cast<char>('A' + d), 0};
            art::centered(dl, fonts_.normal, px(23), {p.x + size / 2, p.y + px(19)}, name, art::kWhite,
                          px(1.6f));
        }
    }
    if (sameType && first.type == SquareType::Property) shopFields();
    if (sameType) targetFields();
    if (selection_.size() == 1) pathFields();

    ImGui::Dummy({0, px(6)});
    const float half = (ImGui::GetContentRegionAvail().x - px(8)) / 2;
    if (glossyButton("Copy", {half, px(44)}, art::Look::Blue)) {
        const auto added = doc_.duplicate(selection_, 64, 64);
        if (!added.empty()) selection_ = added;
    }
    ImGui::SameLine();
    if (glossyButton("Remove", {half, px(44)}, art::Look::Orange)) {
        doc_.remove(selection_);
        selection_.clear();
    }
    if (selection_.size() == 1 && selection_[0] != 0) {
        if (glossyButton("Make this the start", {-FLT_MIN + ImGui::GetContentRegionAvail().x, px(44)},
                         art::Look::Blue)) {
            doc_.setStart(selection_[0]);
            selection_ = {0};
        }
        if (ImGui::IsItemHovered()) help_ = "Players start on this square. It should be a bank.";
    }
}

void Editor::Impl::shopFields() {
    const Square first = doc_.square(selection_.front());
    heading("Shop");
    int value = first.value;
    if (number("Value", value, 0, 32767, 10)) {
        // The price follows until it is set by hand.
        edit("value", [&](Square& s) {
            const bool usual = s.price == usualPrice(s.value);
            s.value = static_cast<std::uint16_t>(value);
            if (usual) s.price = static_cast<std::uint16_t>(usualPrice(value));
        });
    }
    int price = first.price;
    if (number("Price", price, 0, 32767, 1))
        edit("price", [&](Square& s) { s.price = static_cast<std::uint16_t>(price); });
    const bool usual = std::all_of(selection_.begin(), selection_.end(), [&](int i) {
        return doc_.square(i).price == usualPrice(doc_.square(i).value);
    });
    if (!usual) {
        if (ImGui::Button("Use the usual price", {-1, 0})) {
            doc_.endStep();
            edit("", [](Square& s) { s.price = static_cast<std::uint16_t>(usualPrice(s.value)); });
        }
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Kind");
    ImGui::SameLine(px(100));
    ImGui::SetNextItemWidth(-1);
    const boardfile::ShopModel* model = boardfile::findShopModel(first.shopModel);
    if (ImGui::BeginCombo("##kind", model ? model->name : "Not chosen", ImGuiComboFlags_HeightLarge)) {
        for (const boardfile::ShopModel& m : boardfile::shopModels()) {
            char label[64];
            std::snprintf(label, sizeof label, "%s (%d)", m.name, m.value());
            if (ImGui::Selectable(label, m.id == first.shopModel)) {
                doc_.endStep();
                edit("", [&](Square& s) { s.shopModel = static_cast<std::uint8_t>(m.id); });
            }
        }
        ImGui::EndCombo();
    }
}

void Editor::Impl::targetFields() {
    const Square first = doc_.square(selection_.front());
    int param = first.param;
    if (first.type == SquareType::Event) {
        heading("Venture card");
        if (number("Card number", param, 1, 128, 1))
            edit("card", [&](Square& s) { s.param = static_cast<std::uint8_t>(param); });
    } else if (first.type == SquareType::Switch) {
        heading("Switch");
        int cycle = boardfile::switchCycleLength(first.param, host_.limits);
        ImGui::TextUnformatted("Layouts it goes through");
        if (host_.limits.anySwitchCycle) {
            if (number("Count", cycle, 2, 255, 1))
                edit("cycle", [&](Square& s) { s.param = static_cast<std::uint8_t>(cycle); });
        } else {
            for (int n : {2, 4}) {
                char label[8];
                std::snprintf(label, sizeof label, "%d", n);
                if (n == 4) ImGui::SameLine();
                if (glossyButton(label, {px(80), px(40)}, cycle == n ? art::Look::Gold : art::Look::Blue)) {
                    doc_.endStep();
                    edit("", [&](Square& s) { s.param = static_cast<std::uint8_t>(n == 4 ? 4 : 0); });
                }
            }
        }
    } else if (boardfile::paramIsSquare(first.type) && selection_.size() == 1) {
        heading("Leads to");
        char label[48];
        if (param < doc_.count()) {
            std::snprintf(label, sizeof label, "Square %d (%s)", param, typeName(doc_.square(param).type));
        } else {
            std::snprintf(label, sizeof label, "Nowhere yet");
        }
        ImGui::TextUnformatted(label);
        if (glossyButton(tool_ == Tool::Target ? "Click a square..." : "Choose on the board",
                         {ImGui::GetContentRegionAvail().x, px(44)},
                         tool_ == Tool::Target ? art::Look::Gold : art::Look::Blue)) {
            tool_ = tool_ == Tool::Target ? Tool::Select : Tool::Target;
        }
    }
}

void Editor::Impl::pathFields() {
    const int me = selection_.front();
    const Square s = doc_.square(me);
    std::vector<int> from;
    for (const boardfile::Waypoint& w : s.waypoints)
        if (w.entry < doc_.count()) from.push_back(w.entry);
    std::vector<int> to = exits(doc_.board(), me);
    for (int n : from) // turns that were switched off everywhere can come back
        if (std::find(to.begin(), to.end(), n) == to.end()) to.push_back(n);
    std::sort(to.begin(), to.end());
    to.erase(std::remove_if(to.begin(), to.end(), [&](int n) { return n >= doc_.count(); }), to.end());
    if (from.empty()) return;

    heading("Paths");
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float size = px(40);
    const ImU32 ink = art::kWhite;
    // An arrow pointing the way the other square lies.
    const auto arrow = [&](ImVec2 m, int other, bool toward, ImU32 color) {
        ImVec2 d = center(other) - center(me);
        d = d * (1 / std::max(1.0f, length(d)));
        if (!toward) d = d * -1.0f;
        const ImVec2 side{-d.y, d.x};
        const float r = size * 0.30f;
        dl->AddLine(m - d * r, m + d * (r * 0.2f), color, px(6));
        dl->AddTriangleFilled(m + d * r, m - d * (r * 0.05f) + side * (r * 0.75f),
                              m - d * (r * 0.05f) - side * (r * 0.75f), color);
    };
    for (int entry : from) {
        ImGui::PushID(entry);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::Dummy({size, size});
        if (ImGui::IsItemHovered()) hover_ = entry;
        arrow({p.x + size / 2, p.y + size / 2}, entry, false, kFaint);
        ImGui::SameLine();
        ImGui::SetCursorScreenPos({p.x + size + px(4), p.y + px(8)});
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kFaint), "then");
        float x = p.x + px(108);
        for (int exit : to) {
            if (exit == entry) continue;
            ImGui::PushID(exit);
            ImGui::SetCursorScreenPos({x, p.y});
            const bool on = doc_.turnAllowed(me, entry, exit);
            if (ImGui::InvisibleButton("##turn", {size, size})) doc_.setTurn(me, entry, exit, !on);
            if (ImGui::IsItemHovered()) {
                hover_ = exit;
                help_ = on ? "Players who come from there may go this way. Click to stop them."
                           : "Players who come from there can't go this way. Click to let them.";
            }
            const ImVec2 q{x, p.y};
            if (on) {
                art::glossy(dl, q, {q.x + size, q.y + size}, px(8), art::Look::Blue);
            } else {
                dl->AddRect(q, {q.x + size, q.y + size}, IM_COL32(120, 136, 170, 255), px(8), 0, px(2));
            }
            arrow({q.x + size / 2, q.y + size / 2}, exit, true, on ? ink : IM_COL32(120, 136, 170, 255));
            x += size + px(8);
            ImGui::PopID();
        }
        ImGui::SetCursorScreenPos({p.x, p.y + size + px(6)});
        ImGui::PopID();
    }
    ImGui::Dummy({0, 0});
    if (doc_.hasCustomPaths(me) && ImGui::Button("Connect automatically", {-1, 0}))
        doc_.resetPaths({me});
}

void Editor::Impl::boardPanel() {
    const boardfile::BoardSettings& s = doc_.state().settings;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    art::text(dl, fonts_.large, px(28), at, "This board", art::kWhite, px(1.6f));
    ImGui::Dummy({0, px(34)});

    std::string name = boardfile::textFor(s.name, "en");
    ImGui::TextUnformatted("Name");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##name", &name))
        doc_.change("name", [&](State& st) { st.settings.name["en"] = name; });
    if (ImGui::IsItemDeactivated()) doc_.endStep();
    std::string about = boardfile::textFor(s.description, "en");
    ImGui::TextUnformatted("Description");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputText("##about", &about))
        doc_.change("about", [&](State& st) { st.settings.description["en"] = about; });
    if (ImGui::IsItemDeactivated()) doc_.endStep();

    heading("Rules");
    const float half = (ImGui::GetContentRegionAvail().x - px(8)) / 2;
    const bool easy = s.rules == boardfile::RuleSet::Easy;
    const auto rules = [&](const char* label, boardfile::RuleSet r, bool on) {
        if (glossyButton(label, {half, px(44)}, on ? art::Look::Gold : art::Look::Blue)) {
            doc_.endStep();
            doc_.change("", [&](State& st) { st.settings.rules = r; });
        }
    };
    rules("Easy", boardfile::RuleSet::Easy, easy);
    ImGui::SameLine();
    rules("Standard", boardfile::RuleSet::Standard, !easy);

    const auto amount = [&](const char* label, int boardfile::BoardSettings::*field, int min, int max,
                            int step) {
        int v = s.*field;
        if (number(label, v, min, max, step))
            doc_.change(label, [&](State& st) { st.settings.*field = v; });
    };
    using S = boardfile::BoardSettings;
    amount("Starting cash", &S::initialCash, 0, 32767, 100);
    amount("Target", &S::targetAmount, 1, 99999999, 500);
    amount("Salary", &S::baseSalary, 0, 32767, 10);
    amount("Raise per level", &S::salaryIncrement, 0, 32767, 10);
    amount("Highest roll", &S::maxDiceRoll, 4, 9, 1);

    heading("Shops");
    const float full = ImGui::GetContentRegionAvail().x;
    if (glossyButton("Choose shop kinds", {full, px(44)}, art::Look::Blue)) {
        doc_.assignShops();
        say("Every shop has the kind that fits its value best.");
    }
    if (ImGui::IsItemHovered())
        help_ = "Gives each shop a different building and name, to fit its value.";
    heading("Paths");
    if (glossyButton("Connect everything again", {full, px(44)}, art::Look::Blue)) {
        std::vector<int> all;
        for (int i = 0; i < doc_.count(); ++i) all.push_back(i);
        doc_.resetPaths(all);
    }
    if (ImGui::IsItemHovered()) help_ = "Replaces every path, also the ones you changed.";
}

// ---------------------------------------------------------------- popups, keys, files

void Editor::Impl::popups() {
    if (popup_) ImGui::OpenPopup(popup_);
    popup_ = nullptr;
    const ImVec2 middle = ImGui::GetMainViewport()->GetCenter();
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {px(24), px(20)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, px(14));

    ImGui::SetNextWindowPos(middle, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(820), px(560)});
    if (ImGui::BeginPopupModal("Problems", nullptr, kFlags)) {
        ImGui::BeginChild("list", {0, -px(56)});
        bool any = false;
        int n = 0;
        for (Severity severity : {Severity::Error, Severity::Warning}) {
            for (const boardfile::Issue& i : doc_.issues()) {
                if (i.severity != severity) continue;
                ImGui::PushID(n++);
                if (!any) ImGui::TextUnformatted("Click a line to go to its square.");
                any = true;
                const ImVec2 p = ImGui::GetCursorScreenPos();
                const float width = ImGui::GetContentRegionAvail().x;
                const ImVec2 box = ImGui::CalcTextSize(i.message.c_str(), nullptr, false, width - px(48));
                if (ImGui::Selectable("##i", false, 0, {0, box.y + px(12)}) && i.square >= 0) {
                    if (i.layout >= 0) doc_.setLayout(i.layout);
                    selection_ = {i.square};
                    camera_ = center(i.square);
                    tool_ = Tool::Select;
                    ImGui::CloseCurrentPopup();
                }
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 m{p.x + px(16), p.y + px(17)};
                dl->AddCircleFilled(m, px(13), severity == Severity::Error ? kRed : IM_COL32(240, 150, 20, 255));
                art::centered(dl, fonts_.normal, px(20), m, "!");
                dl->AddText(fonts_.normal, ImGui::GetFontSize(), {p.x + px(40), p.y + px(5)}, art::kWhite,
                            i.message.c_str(), nullptr, width - px(48));
                ImGui::PopID();
            }
        }
        if (!any) ImGui::TextWrapped("No problems found. The board is ready to play.");
        ImGui::EndChild();
        ImGui::SetCursorPosX(px(820 - 24 - 140));
        if (glossyButton("Close", {px(140), px(46)}, art::Look::Blue) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(middle, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(720), px(640)});
    if (ImGui::BeginPopupModal("Open a board", nullptr, kFlags)) {
        art::text(ImGui::GetWindowDrawList(), fonts_.large, px(30), ImGui::GetCursorScreenPos(),
                  "Open a board", art::kWhite, px(1.6f));
        ImGui::Dummy({0, px(38)});
        ImGui::BeginChild("list", {0, -px(56)});
        if (entries_.empty()) ImGui::TextWrapped("There are no saved boards yet.");
        for (const BoardEntry& e : entries_) {
            ImGui::PushID(e.path.c_str());
            if (glossyButton(e.name.c_str(), {ImGui::GetContentRegionAvail().x - px(8), px(50)},
                             art::Look::Blue)) {
                const std::string error = doc_.open(e.path);
                if (error.empty()) {
                    selection_.clear();
                    tool_ = Tool::Select;
                    fitNext_ = true;
                } else {
                    say("Could not open " + e.name + ". " + error, true);
                }
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::SetCursorPosX(px(720 - 24 - 140));
        if (glossyButton("Cancel", {px(140), px(46)}, art::Look::Blue) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::SetNextWindowPos(middle, ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({px(640), 0});
    asking_ = ImGui::BeginPopupModal("Unsaved", nullptr, kFlags);
    if (asking_) {
        ImGui::TextWrapped("Save the changes to this board?");
        ImGui::Dummy({0, px(12)});
        const ImVec2 size{px(188), px(48)};
        if (glossyButton("Save", size, art::Look::Gold)) {
            asking_ = false;
            ImGui::CloseCurrentPopup();
            if (save()) go(after_);
        }
        ImGui::SameLine();
        if (glossyButton("Don't save", size, art::Look::Orange)) {
            asking_ = false;
            ImGui::CloseCurrentPopup();
            go(after_);
        }
        ImGui::SameLine();
        if (glossyButton("Cancel", size, art::Look::Blue) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            asking_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

void Editor::Impl::keys() {
    if (ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) ||
        drag_ != Drag::None) {
        return;
    }
    const auto chord = [](ImGuiKeyChord c) { return ImGui::IsKeyChordPressed(c); };
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Z)) doc_.undo();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Y) || chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
        doc_.redo();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_S)) save();
    if (chord(ImGuiKey_F)) fit();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_A)) {
        tool_ = Tool::Select;
        selection_.clear();
        for (int i = 0; i < doc_.count(); ++i) selection_.push_back(i);
    }
    if (chord(ImGuiKey_Escape)) {
        if (tool_ != Tool::Select) {
            tool_ = Tool::Select;
        } else {
            selection_.clear();
        }
    }
    keepSelectionValid(); // after an undo
    if (selection_.empty()) return;
    if (chord(ImGuiKey_Delete) || chord(ImGuiKey_Backspace)) {
        doc_.remove(selection_);
        selection_.clear();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_D)) {
        const auto added = doc_.duplicate(selection_, 64, 64);
        if (!added.empty()) selection_ = added;
    }
    const int dx = chord(ImGuiKey_RightArrow) - chord(ImGuiKey_LeftArrow);
    const int dy = chord(ImGuiKey_DownArrow) - chord(ImGuiKey_UpArrow);
    if (dx || dy) {
        doc_.beginMove(selection_);
        doc_.moveBy(dx * kStep, dy * kStep);
        doc_.endMove();
    }
}

bool Editor::Impl::save() {
    std::string path = doc_.path();
    if (path.empty()) {
        // A new board gets a folder of its own, and never replaces another.
        const std::string base = fileNameFor(boardfile::textFor(doc_.state().settings.name, "en"));
        std::string name = base;
        std::error_code ec;
        for (int n = 2; std::filesystem::exists(toPath(host_.folder) / name, ec); ++n)
            name = base + "_" + std::to_string(n);
        path = toUtf8(toPath(host_.folder) / name / (name + ".yaml"));
    }
    const std::string error = doc_.save(path);
    if (error.empty()) {
        say("Saved.");
    } else {
        say("Could not save. " + error, true);
    }
    return error.empty();
}

void Editor::Impl::leave(After what) {
    if (doc_.unsaved()) {
        after_ = what;
        asking_ = true;
        popup_ = "Unsaved";
    } else {
        go(what);
    }
}

void Editor::Impl::go(After what) {
    if (what == After::Leave) open_ = false;
    if (what == After::New) {
        doc_ = Document();
        doc_.setLimits(host_.limits);
        selection_.clear();
        fitNext_ = true;
    }
    if (what == After::Open) {
        entries_ = host_.boards ? host_.boards() : std::vector<BoardEntry>{};
        popup_ = "Open a board";
    }
}

Editor::Editor(Host host) : impl_(std::make_unique<Impl>(std::move(host))) {}
Editor::~Editor() = default;
void Editor::loadFonts(float scale) { impl_->loadFonts(scale); }
bool Editor::draw() { return impl_->draw(); }
void Editor::leave() { impl_->askToLeave(); }
bool Editor::leaving() const { return impl_->leaving(); }
Document& Editor::document() { return impl_->doc_; }

} // namespace boardeditor
