// The pages of the game's lists of records: venture cards, results, achievements and characters.
//
// They turn with Left and Right. In the lists where something can be selected (Game::ChanceListUI and
// Game::CharacterAnalizeUI) that only works while the bar with the page's name is selected, and nothing says so: on a
// card, Left and Right go to the next card. So a click on an arrow and the buttons for tabs select the bar first, and
// then press Left or Right for the player.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_page_arrows.h"

#include <cstdint>

#include "fs_game_menu_parts.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_prompts.h"
#include "memory.h"

namespace FsPageArrows {
namespace PageArrows {    // named, because the runtime's files are compiled together
constexpr uint32_t kSelected = 0x570, kPressState = 0x5B4;    // Game::SelectMenuUIBase

struct List { uint32_t ui = 0, bar = 0, frame = 0; };    // and which of its buttons is the bar
List g_list;
uint32_t g_frame = 0;
} // namespace PageArrows
using namespace PageArrows;

void NoteList(uint32_t screen) {
    switch (Memory::Read32(screen)) {
    case 0x8047FC88: g_list = {screen, 32, FsInput::Frame()}; break;    // ChanceListUI: after the cards
    case 0x8047FDD0: g_list = {screen, 4, FsInput::Frame()}; break;     // CharacterAnalizeUI
    default: break;
    }
}

void EachFrame(CpuContext* ctx, int clicked) {
    using namespace FsGameMenu::parts;
    FsPrompts::ShowPages();
    if (g_frame == FsInput::Frame()) return;
    g_frame = FsInput::Frame();
    const uint32_t pressed = Pressed();
    if (clicked == 0 && (pressed & kCancel) == 0)    // "With friends" is one of them together with Back
        clicked = (pressed & kNext) != 0 ? 1 : (pressed & kPrevious) != 0 ? -1 : 0;
    if (clicked == 0) return;
    // A single card covers its list, which doesn't run then.
    if (g_list.ui != 0 && g_frame - g_list.frame <= 1) {
        if (Memory::Read32(g_list.ui + kPressState) != 0) return;
        if (Memory::Read32(g_list.ui + kSelected) != g_list.bar) {
            const FsGuest::Stack stack(ctx);
            FsGuest::Call(ctx, 0x801FBA2C, {g_list.ui, g_list.bar, 1});    // Select
        }
    }
    FsInput::Tap(clicked < 0 ? kLeft : kRight, static_cast<int>(g_frame));
}

} // namespace FsPageArrows
