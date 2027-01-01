#include "fs_game_hold.h"

#include "board_editor.h"
#include "fs_freeze.h"
#include "fs_game_menu.h"
#include "fs_input.h"
#include "fs_match_lines.h"
#include "fs_mii_face.h"
#include "fs_mii_maker.h"
#include "mod_editor.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_online_timer.h"
#include "fs_online_watch.h"
#include "fs_settings.h"
#include "fs_quick_chat.h"
#include "tool_window.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

namespace GameHold {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {
bool g_paused = false;
bool g_held = false;
bool g_untilPress = false;
} // namespace detail

bool Covered() { return FsMiiMaker::IsOpen(); }

// In a match with others the pause is everybody's.
bool Paused() { return OnlineMatch::Playing() ? OnlineRoom::Paused() : detail::g_paused; }
bool WantsPause() { return OnlineMatch::Playing() ? OnlineRoom::WantsPause() : detail::g_paused; }
void SetPaused(bool paused) {
    if (OnlineMatch::Playing()) OnlineRoom::WantPause(paused);
    else detail::g_paused = paused;
    detail::g_untilPress = false;
}
void PauseUntilPress() {
    SetPaused(true);
    detail::g_untilPress = true;
    FsInput::AtNextPress([] {
        if (!detail::g_untilPress || !WantsPause()) return false;
        SetPaused(false);
        return true;
    });
}

bool Hold() {
    FsFreeze::Beat();
    if (detail::g_held && OnlineMatch::Playing()) OnlineRoom::EveryFrame();    // the game doesn't do it now
    detail::g_held = Paused() || Covered();
    if (Covered()) FsMiiFace::WhileHeld();
    return detail::g_held;
}

bool Held() { return detail::g_held; }

void DrawNotice(float top) {
    QuickChat::Draw();
    FsGameMenu::DrawBar();
    using FsMatchLines::Line;
    float width = 0;
    if (Covered() || !FsMatchLines::Shown(width)) return;
    std::vector<Line> lines;
    std::string pause = OnlineMatch::Playing() ? OnlineRoom::PauseText(detail::g_untilPress)
                              : detail::g_paused     ? detail::g_untilPress ? "Press any button of the game to go on." : "To go on, choose Pause in the Game menu again."
                                                     : "";
    if (!pause.empty()) lines.push_back({"Pause", std::move(pause), FsMatchLines::kPause});
    for (Line& news : OnlineRoom::News()) lines.push_back(std::move(news));
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const float first = FsMatchLines::Covered(top) + 7, widest = width * 0.72f;
    float y = first;
    for (const Line& line : lines) y += FsMatchLines::Draw(list, line, width / 2, y, 0.5f, widest) + FsMatchLines::kGap;
    if (const auto clock = OnlineTimer::Now())
        FsMatchLines::Draw(list, {"Time", OnlineTimer::Text(*clock), clock->up || clock->left <= OnlineTimer::kHurry ? FsMatchLines::kTime : FsMatchLines::kNeutral},
                           width / 2, 450, 0.5f, widest);
    if (const auto watchers = OnlineWatch::Watchers(); !watchers.empty() && OnlineMatch::Playing())
        // Below the frames per second, which are in the same corner.
        FsMatchLines::DrawEye(list, static_cast<int>(watchers.size()), width - 12,
                              settings_overlay::ShowFpsItem().mark == FsMenu::Item::Mark::None ? first : FsMatchLines::Covered(top + 46));
}

bool HoldExit() {
    if (BoardEditor::HoldExit() || ModEditor::HoldExit()) return true;
    if (!FsMiiMaker::HoldExit()) return false;
    ToolWindow::ShowGame();
    return true;
}

} // namespace GameHold
