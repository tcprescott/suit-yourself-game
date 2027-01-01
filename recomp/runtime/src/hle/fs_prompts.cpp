// Prompts of ours at the bottom of the game's menus; see fs_prompts.h.
//
// Game::GameSequenceManager has places for three prompts: "Back", "With friends", and one on the right that few of its
// screens use. A fourth is on the title bar. Its scenes set them with the functions called here.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_prompts.h"

#include <algorithm>
#include <array>

#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "memory.h"

namespace FsPrompts {
namespace Prompts {    // named, because the runtime's files are compiled together
constexpr uint32_t kManager = 0x80817DC4, kThirdPrompt = 0x2DC, kInput = 0x17C;
constexpr uint32_t kButtonOne = 8, kButtonTwo = 9, kNone = 0xB;    // GameSceneBase::SEQ_INPUT

constexpr uint32_t kFirstText = 0x30001000;    // fs_game_menu.cpp has the ones below
enum : uint32_t { kThird, kPrevious, kNext, kTexts };
std::array<std::string, kTexts> g_texts;

enum class Kind { None, Third, Pages };
Kind g_wanted = Kind::None, g_shown = Kind::None;
uint32_t g_frame = 0;      // when it was asked for last
uint32_t g_manager = 0;    // the one that shows it

void Want(Kind kind) {
    g_wanted = kind;
    g_frame = FsInput::Frame();
}

// The place on the right is as wide as "Back" needs, and the game breaks a longer text into two lines.
constexpr uint32_t kLayout = 0x28, kRootPane = 0x50, kChildren = 0x14, kName = 0xBC, kVisible = 0xBB;
constexpr uint32_t kTextBox = 0x804A2148, kText = 0xD8, kFontWidth = 0xE8, kTextLength = 0xFE;    // nw4r::lyt::TextBox
std::string g_fit;
struct Fitted {
    uint32_t pane = 0;
    float width = 0, normal = 0;
    std::string text;
} g_fitted;

// Ours have no letters beyond U+07FF.
std::string TextOf(uint32_t pane) {
    std::string out;
    const uint32_t letters = Memory::Read32(pane + kText), count = letters == 0 ? 0 : Memory::Read16(pane + kTextLength);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        const uint32_t c = Memory::Read16(letters + i * 2);
        if (c == 0) break;
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else {
            out += static_cast<char>(0xC0 | (c >> 6 & 0x1F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}
// The visible text box with this text inside a pane, or 0.
uint32_t FindBox(uint32_t pane, const std::string& text, int depth = 0) {
    const uint32_t end = pane + kChildren;
    int most = 64;
    for (uint32_t node = Memory::Read32(end); depth < 12 && node != end && node != 0 && most-- > 0; node = Memory::Read32(node)) {
        const uint32_t child = node - 4;
        if ((Memory::Read8(child + kVisible) & 1) == 0) continue;
        if (Memory::Read32(child) == kTextBox && TextOf(child) == text) return child;
        if (const uint32_t found = FindBox(child, text, depth + 1)) return found;
    }
    return 0;
}

void Fit(CpuContext* ctx, uint32_t prompt) {
    if (g_fit.empty() || prompt == 0) return;
    const uint32_t layout = Memory::Read32(prompt + kLayout), root = layout == 0 ? 0 : Memory::Read32(layout + kRootPane);
    if (root == 0) return;
    const uint32_t pane = FindBox(root, g_fit);
    if (pane == 0) {    // another text of the game's may come next
        if (g_fitted.pane != 0 && Memory::Read32(g_fitted.pane) == kTextBox && Memory::ReadFloat32(g_fitted.pane + kFontWidth) == g_fitted.width)
            Memory::WriteFloat32(g_fitted.pane + kFontWidth, g_fitted.normal);
        g_fitted = {};
        return;
    }
    const float width = Memory::ReadFloat32(pane + kFontWidth);
    const bool narrowed = pane == g_fitted.pane && width == g_fitted.width;
    if (narrowed && g_fit == g_fitted.text) return;
    const float normal = narrowed ? g_fitted.normal : width;
    Memory::WriteFloat32(pane + kFontWidth, normal);
    const FsGuest::Stack stack(ctx, 0x20);
    FsGuest::MakeString(ctx, stack.at(0), g_fit);
    FsGuest::Call(ctx, 0x800DC574, {layout, pane + kName, stack.at(0)});    // SetLayoutAdjustText
    FsGuest::DropString(ctx, stack.at(0));
    // It fits a text to exactly the width of its place, so a short one gets letters that are too wide.
    const float fitted = std::min(normal, Memory::ReadFloat32(pane + kFontWidth) * 0.98f);
    Memory::WriteFloat32(pane + kFontWidth, fitted);
    g_fitted = {pane, fitted, normal, g_fit};
}
} // namespace Prompts
using namespace Prompts;

void ShowThird(const std::string& text) {
    g_texts[kThird] = text;
    Want(Kind::Third);
}
void FitThird(const std::string& text) {
    g_fit = text;
}
void ShowPages() { Want(Kind::Pages); }

void EveryFrame(CpuContext* ctx) {
    if (g_wanted != Kind::None && FsInput::Frame() - g_frame > 2) g_wanted = Kind::None;
    const uint32_t manager = Memory::Read32(kManager);
    if (manager != g_manager) {    // gone with everything it showed
        g_shown = Kind::None;
        g_fitted = {};
    }
    g_manager = manager;
    if (manager == 0) return;
    Fit(ctx, Memory::Read32(manager + kThirdPrompt));
    if (g_wanted == g_shown) return;

    // The functions belong to a scene, but don't use it.
    const FsGuest::Stack stack(ctx);
    const uint32_t third = Memory::Read32(manager + kThirdPrompt);
    if (g_shown != Kind::None && third != 0 && Memory::Read32(third + kInput) == kButtonTwo) FsGuest::Call(ctx, 0x80167D50, {0, 1, 0});    // SetShortCut: none
    if (g_shown == Kind::Pages) {
        FsGuest::Call(ctx, 0x80167D7C, {0, kNone, 0xFFFFFFFF});    // SetGuide, on the title bar
        FsGuest::Call(ctx, 0x80167D3C, {0, 1});                    // SetBackTitleEnable: "With friends"
    }
    if (g_wanted == Kind::Third) {
        FsGuest::Call(ctx, 0x80167D48, {0, 1, kButtonTwo, kFirstText + kThird});    // SetShortCut
        FitThird(g_texts[kThird]);
    } else if (g_wanted == Kind::Pages) {
        g_texts[kPrevious] = FsGameMenu::Words("Previous page", "Page précédente", "Página anterior");
        g_texts[kNext] = FsGameMenu::Words("Next page", "Page suivante", "Página siguiente");
        FsGuest::Call(ctx, 0x80167D48, {0, 1, kButtonTwo, kFirstText + kPrevious});
        FitThird(g_texts[kPrevious]);
        FsGuest::Call(ctx, 0x80167D7C, {0, kButtonOne, kFirstText + kNext});
        FsGuest::Call(ctx, 0x80167D3C, {0, 0});
    }
    g_shown = g_wanted;
}

const std::string* FindText(uint32_t message) {
    return message >= kFirstText && message - kFirstText < kTexts ? &g_texts[message - kFirstText] : nullptr;
}

} // namespace FsPrompts
