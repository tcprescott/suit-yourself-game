// Writes "Suit Yourself" and the version in the top left corner of the title screen, so that a player or a screenshot
// shows which program and which version this is, and below them when a newer one is out. The commit stands small beside
// the version, and alone in a build that has no version. It is drawn over the finished picture. The game's own title
// screen stays as it is.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#include "fs_title_label.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>

#include "fs_icon_art.h"
#include "fs_update.h"
#include "memory.h"

namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept;
}

namespace FsTitleLabel {
namespace {
constexpr uint32_t kSequence = 0x80817DC4u, kScene = 0x2A8u;    // as in Game::GameSceneBase::GetNowScene
constexpr uint32_t kTitle = 1;
constexpr int kWait = 25;    // frames; the title screen comes out of white first

std::atomic<int> g_shown{0};    // frames on the title screen

struct Text {
    std::vector<FsIconArt::Line> lines;
    float width = 0;    // when a capital is 10 high
    explicit Text(std::string_view words) {
        std::string capitals(words);
        for (char& c : capitals) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        width = FsIconArt::Strokes(capitals, lines);
    }

    // `height` is that of a capital. Strokes have round ends, so that corners are closed.
    void Draw(ImDrawList& list, ImVec2 at, float height, float thick, ImU32 color) const {
        const float scale = height / 10.0f;
        for (const FsIconArt::Line& line : lines) {
            const ImVec2 a(at.x + line.a.x * scale, at.y + line.a.y * scale), b(at.x + line.b.x * scale, at.y + line.b.y * scale);
            list.AddLine(a, b, color, thick);
            list.AddCircleFilled(a, thick / 2, color, 24);
            list.AddCircleFilled(b, thick / 2, color, 24);
        }
    }
};
} // namespace

void Update() {
    const uint32_t sequence = Memory::Read32(kSequence);
    const bool title = sequence != 0 && Memory::Read32(sequence + kScene) == kTitle;
    g_shown = title ? std::min(g_shown + 1, kWait) : 0;
}

void Draw() {
    float left = 0, top = 0, width = 0, height = 0;    // the game's picture as parts of the window, without black bars
    if (g_shown < kWait || !aurora::window::get_picture_area(left, top, width, height)) return;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float unit = height * viewport->Size.y / 480.0f;
    const ImVec2 at(viewport->Pos.x + left * viewport->Size.x + 22 * unit, viewport->Pos.y + top * viewport->Size.y + 20 * unit);

    static const Text name("Suit Yourself");
    static const bool released = !FsUpdate::IsTestBuild();
    static const auto named = [](const char* what, const std::string& which) { return Text(which.empty() ? which : what + which); };
    static const Text version = named(released ? "Version " : "Build ", FsUpdate::Current());
    static const Text commit = named("Build ", released ? FsUpdate::Commit() : "");
    const ImVec2 below(at.x, at.y + 22 * unit);
    const ImVec2 beside(below.x + (version.width * 0.8f + 11) * unit, below.y + 1.7f * unit);
    const ImU32 dark = IM_COL32(24, 36, 120, 255), light = IM_COL32(255, 255, 255, 255);    // the logo's blue
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    name.Draw(list, at, 13 * unit, 6.4f * unit, dark);
    version.Draw(list, below, 8 * unit, 4.4f * unit, dark);
    commit.Draw(list, beside, 6.3f * unit, 3.8f * unit, dark);
    name.Draw(list, at, 13 * unit, 2.6f * unit, light);
    version.Draw(list, below, 8 * unit, 1.4f * unit, light);
    commit.Draw(list, beside, 6.3f * unit, 1.1f * unit, IM_COL32(205, 220, 255, 255));

    const std::string newer = FsUpdate::Newer();
    if (newer.empty()) return;
    static std::string shown;
    static Text news("");
    if (newer != shown) news = Text("Version " + (shown = newer) + " is out");
    const ImVec2 last(at.x, below.y + 17 * unit);
    news.Draw(list, last, 8 * unit, 4.4f * unit, dark);
    news.Draw(list, last, 8 * unit, 1.4f * unit, IM_COL32(255, 224, 96, 255));
}

} // namespace FsTitleLabel
