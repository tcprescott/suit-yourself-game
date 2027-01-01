// Our screens during a match: "Other" in the turn menu has a line "Suit Yourself", and its screens are lists in the
// same window (Game::MenuWindowUI).
//
// In a match every press in a menu is a decision: it goes to the other computers and into the match log. Ours must not,
// because a volume or a pause is nobody else's business, so the window's own code never sees a press while one of our
// screens is open. To the match, the player is still looking at "Other".
#include "fs_game_menu_parts.h"

#include <algorithm>
#include <map>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_mouse.h"
#include "fs_own_screens.h"
#include "fs_party.h"
#include "fs_picture_text.h"
#include "fs_seats.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsGameMenu {
namespace {
using namespace parts;
using FsGuest::Call;
using FsGuest::Stack;
using ::GuestFunctions::NextTranslation;

// Game::GameProgress and its Game::GPProcOtherMenu
constexpr uint32_t kProgress = 0x18, kProcStep = 0x28;    // of the procedure
constexpr uint32_t kMode = 0x38, kMenu = 0x314, kCurrent = 0x408;
// Game::MenuWindowUI
constexpr uint32_t kLines = 0xF0, kEnabled = 0x118, kAnswers = 0x124, kState = 0x164, kSelected = 0x168, kCount = 0x178;
enum : uint32_t { kClosed = 0, kReady = 2, kGone = 6 };
constexpr size_t kMostLines = 10;    // a longer list scrolls

const Screen* g_screen = nullptr;
std::vector<Button> g_list;
std::optional<Message> g_message;    // it is on screen in place of the list
std::map<const Screen*, int32_t> g_places;
std::map<const Screen*, size_t> g_firsts;    // the first line that shows, of more than fit
size_t g_all = 0;                    // lines, also those that don't fit
uint32_t g_menu = 0;                 // the window that is ours at the moment
bool g_wanted = false;               // our line in "Other" was pressed

void CallVirtual(CpuContext* ctx, uint32_t object, uint32_t offset) { Call(ctx, Memory::Read32(Memory::Read32(object) + offset), {object}); }

// The game's own tags start with "<"; texts of others may have them by chance.
std::string Plain(std::string text) {
    std::ranges::replace(text, '<', '(');
    std::ranges::replace(text, '>', ')');
    return text;
}

void ReadList() {
    if (g_message) {
        g_list.clear();
        if (g_message->question) g_list = {{Words("Yes", "Oui", "Sí")}, {Words("No", "Non", "No")}};
        else g_list = {{"OK"}};
        return;
    }
    g_list = g_screen->buttons ? g_screen->buttons() : std::vector<Button>{};
    g_all = g_list.size();
    if (g_all <= kMostLines) return;
    size_t& first = g_firsts[g_screen];
    first = Scrolled(first, 0, kMostLines, g_all);
    g_list.erase(g_list.begin(), g_list.begin() + static_cast<std::ptrdiff_t>(first));
    g_list.resize(kMostLines);
}

bool Scrolls() { return !g_message && g_all > kMostLines; }
void ScrollTo(size_t first) {
    if (std::exchange(g_firsts[g_screen], first) != first) g_refresh = true;
}

void SetLines(CpuContext* ctx) {
    for (size_t i = 0; i < g_list.size(); ++i) {
        const Stack stack(ctx, 16);
        FsGuest::MakeString(ctx, stack.at(0), Plain(g_list[i].label));
        Call(ctx, 0x801ECA90u, {g_menu, static_cast<uint32_t>(i), static_cast<uint32_t>(i), stack.at(0), 1});    // SetSelector
        FsGuest::DropString(ctx, stack.at(0));
    }
}

void OpenWindow(CpuContext* ctx, uint32_t progress) {
    ReadList();
    const Stack stack(ctx, 32);
    const std::string text = g_message ? g_message->text : g_screen->title ? g_screen->title() : "";
    FsGuest::MakeString(ctx, stack.at(0), "");
    FsGuest::MakeString(ctx, stack.at(16), Plain(text));
    Call(ctx, 0x801EC2BCu, {g_menu, Memory::Read32(progress + kMode), 0x1000u | static_cast<uint32_t>(g_list.size()), stack.at(0), stack.at(16), 0});
    FsGuest::DropString(ctx, stack.at(0));
    FsGuest::DropString(ctx, stack.at(16));
    SetLines(ctx);
    const int32_t place = g_message ? 0 : std::clamp(g_places[g_screen], 0, std::max(0, static_cast<int32_t>(g_list.size()) - 1));
    Memory::Write32(g_menu + kSelected, static_cast<uint32_t>(place));
}

void Select(CpuContext* ctx, int32_t line) {
    const auto now = static_cast<int32_t>(Memory::Read32(g_menu + kSelected));
    if (line == now) return;
    if (now >= 0) CallVirtual(ctx, Memory::Read32(g_menu + kLines + static_cast<uint32_t>(now) * 4), 0x30);
    Memory::Write32(g_menu + kSelected, static_cast<uint32_t>(line));
    CallVirtual(ctx, Memory::Read32(g_menu + kLines + static_cast<uint32_t>(line) * 4), 0x2C);
    Call(ctx, 0x800B2B24u, {g_menu});    // BaseUI::OnChange, the sound
}

void StartClosing(CpuContext* ctx) { Call(ctx, 0x801EC8C0u, {g_menu, 0}); }

void Answer(CpuContext* ctx, bool ok) {
    const auto line = static_cast<int32_t>(Memory::Read32(g_menu + kSelected));
    if (g_message) {
        const Message message = *std::exchange(g_message, std::nullopt);
        if (message.then) message.then(ok && line == 0);
        StartClosing(ctx);
        return;
    }
    g_places[g_screen] = line;
    if (!ok) {
        g_screen->back ? g_screen->back() : Back();
    } else if (line >= 0 && line < static_cast<int32_t>(g_list.size())) {
        const Button button = g_list[static_cast<size_t>(line)];
        if (button.chosen) button.chosen();
        else if (button.change) button.change(0);
        g_refresh = true;
    }
}

// The list is on screen and still.
void Use(CpuContext* ctx) {
    if (g_screen->each && !g_message) g_screen->each();
    const auto count = static_cast<int32_t>(g_list.size()), line = static_cast<int32_t>(Memory::Read32(g_menu + kSelected));
    const uint32_t pressed = Pressed();
    if (Scrolls()) {
        FsMouse::Edges lines;
        const auto picture = FsPictureText::Picture();
        if (picture && FsMouse::FindLines(ctx, g_menu, lines))
            ShowBar({lines.right * picture->halfWidth + 10, (lines.top + 1) * 240, (lines.bottom + 1) * 240}, g_firsts[g_screen], kMostLines, g_all);
    }
    const auto past = [&](int way) {    // from the first line that shows or the last one: the list moves, and at its end goes round
        const size_t now = g_firsts[g_screen], next = Scrolled(now, way, kMostLines, g_all);
        ScrollTo(next != now ? next : way > 0 ? 0 : g_all - kMostLines);
        if (next == now) Select(ctx, way > 0 ? 0 : count - 1);
        else Call(ctx, 0x800B2B24u, {g_menu});    // BaseUI::OnChange, the sound
    };
    if (const auto dragged = Scrolls() ? DragBar() : std::nullopt) {
        FsInput::SetOver(FsInput::Over::Nothing);
        ScrollTo(*dragged);
    } else if (const int32_t pointed = FsMouse::PointedLine(ctx, g_menu); pointed >= 0) Select(ctx, pointed);
    else if (Scrolls() && (pressed & kUp) != 0 && line == 0) past(-1);
    else if (Scrolls() && (pressed & kDown) != 0 && line == count - 1) past(1);
    else if ((pressed & kUp) != 0) Select(ctx, (line + count - 1) % count);
    else if ((pressed & kDown) != 0) Select(ctx, (line + 1) % count);
    else if ((pressed & (kLeft | kRight)) != 0 && line >= 0 && line < count && g_list[static_cast<size_t>(line)].change) {
        const auto change = g_list[static_cast<size_t>(line)].change;
        change((pressed & kLeft) != 0 ? -1 : 1);
        Call(ctx, 0x800B2B24u, {g_menu});
        g_refresh = true;
    } else if ((pressed & kOk) != 0) {
        Call(ctx, 0x800B2B18u, {g_menu});    // BaseUI::OnSelect
        Answer(ctx, true);
    } else if ((pressed & kCancel) != 0) {
        Call(ctx, 0x800B2B30u, {g_menu});    // BaseUI::OnCancel
        Answer(ctx, false);
    }
    if (Memory::Read32(g_menu + kState) != kReady) return;
    if (g_toShow) {
        g_message = std::exchange(g_toShow, std::nullopt);
        StartClosing(ctx);
    } else if (g_going) {
        StartClosing(ctx);
    } else if (std::exchange(g_refresh, false) && !g_message) {
        const size_t before = g_list.size();
        ReadList();
        if (g_list.size() == before) SetLines(ctx);
        else StartClosing(ctx);
    }
}

void End() {
    g_screen = nullptr;
    g_menu = 0;
    g_list.clear();
    g_message.reset();
    g_toShow.reset();
    g_going.reset();
    g_shown = nullptr;
    g_refresh = g_wanted = false;
}
} // namespace

bool OpensInMatch(uint32_t progress) {
    const auto seat = static_cast<int>(Memory::Read32(progress + kCurrent));
    return FsSeats::Who(seat) == FsSeats::Plays::Person && FsParty::PhonesOf(seat) == 0;
}

void ForgetMatch() { End(); }

bool RunInMatch(CpuContext* ctx, uint32_t proc) {
    const uint32_t progress = Memory::Read32(proc + kProgress), menu = Memory::Read32(progress + kMenu);
    if (g_screen == nullptr) {
        if (!std::exchange(g_wanted, false)) return false;
        End();
        g_screen = g_shown = &FsOwnScreens::InMatch();
        g_menu = menu;
        g_places[g_screen] = 0;
        StartClosing(ctx);
        return true;
    }
    const uint32_t state = Memory::Read32(menu + kState);
    if (state == kClosed) {    // the match was taken back to an earlier moment meanwhile
        End();
        return false;
    }
    if (state == kReady && !OpensInMatch(progress)) {
        // The computer has the seat now. It cancels what is open, and it knows "Other".
        g_message.reset();
        g_toShow.reset();
        g_going = Destination{};
        StartClosing(ctx);
    } else if (state == kReady) {
        Use(ctx);
    } else if (state == kGone) {    // and now the next one
        Call(ctx, 0x801EC7C8u, {menu});    // Close
        if (const auto going = std::exchange(g_going, std::nullopt)) {
            if (going->screen == nullptr) {
                End();
                Memory::Write32(proc + kProcStep, 0);    // the game opens "Other" again
                return true;
            }
            if (going->forward && going->screen != g_screen) {
                g_places[going->screen] = 0;
                g_firsts[going->screen] = 0;
            }
            g_screen = g_shown = going->screen;
        }
        OpenWindow(ctx, progress);
    }
    return true;
}

// Game::MenuWindowUI::exec_has_sub(): reads the player's input while the window is open.
extern "C" void FS_MenuWindowRuns(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801ECD48u);
    const uint32_t menu = ctx->gpr[3];
    if (Memory::Read32(menu + kState) == kReady) {
        if (menu == g_menu && g_screen != nullptr) return;
        const auto line = static_cast<int32_t>(Memory::Read32(menu + kSelected));
        if ((Pressed() & kOk) != 0 && line >= 0 && line < 10 &&
            Memory::Read32(menu + kAnswers + static_cast<uint32_t>(line) * 4) == static_cast<uint32_t>(kMatchRow)) {
            Call(ctx, 0x800B2B18u, {menu});
            g_wanted = true;
            return;
        }
    }
    if (g_wanted) return;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01ECD48, FS_MenuWindowRuns, "FS_MenuWindowRuns");

} // namespace FsGameMenu
