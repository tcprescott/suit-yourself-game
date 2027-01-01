// See fs_player_list.h. Reads Game::PlayerStatusUI, which has a Game::PlayerStatusOne for each player. Each of those has
// two layouts: a line of the list and the bigger box. What isn't shown is hidden or pushed out of the picture.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_player_list.h"

#include <algorithm>
#include <cstdint>

#include "fs_guest.h"
#include "memory.h"

namespace FsPlayerList {
namespace playerlist {

constexpr uint32_t kProgress = 0x80817708;                   // Game::GameProgress::Get()
constexpr uint32_t kStatus = 0x348;                          // GameProgress::GetPlayerStatusUI
constexpr uint32_t kOnes = 0x38, kOneSize = 0x1288;          // the four PlayerStatusOne
constexpr uint32_t kLine = 0x878, kBox = 0x930, kPlayer = 0x8E4;
constexpr uint32_t kRootPane = 0x50, kChildren = 0x14, kTextBox = 0x804A2148;    // vtable of nw4r::lyt::TextBox

bool IsName(uint32_t pane) {    // "t_name..."; no other text of these layouts begins so
    return Memory::Read32(pane) == kTextBox && Memory::Read32(pane + 0xBC) == 0x745F6E61 && Memory::Read16(pane + 0xC0) == 0x6D65;
}
// The visible name inside a pane, or 0.
uint32_t Find(uint32_t pane, int depth = 0) {
    if (depth == 12) return 0;
    const uint32_t end = pane + kChildren;
    int most = 64;
    for (uint32_t node = Memory::Read32(end); node != end && node != 0 && most-- > 0; node = Memory::Read32(node)) {
        const uint32_t child = node - 4;
        if ((Memory::Read8(child + 0xBB) & 1) == 0) continue;
        if (IsName(child)) return child;
        if (const uint32_t found = Find(child, depth + 1)) return found;
    }
    return 0;
}

// The four PlayerStatusOne, or 0 while no match is being played.
uint32_t Ones() {
    const uint32_t progress = Memory::Read32(kProgress);
    const uint32_t status = progress == 0 || static_cast<int32_t>(Memory::Read32(progress + 0x38)) < 0 ? 0 : Memory::Read32(progress + kStatus);
    return status == 0 ? 0 : status + kOnes;
}

} // namespace playerlist

std::optional<Name> NameOf(int player, float width) {
    using namespace playerlist;
    const uint32_t first = Ones();
    for (uint32_t one = first, end = one + 4 * kOneSize; first != 0 && one < end; one += kOneSize) {
        if (Memory::Read32(one + kPlayer) != static_cast<uint32_t>(player)) continue;
        for (const uint32_t which : {kLine, kBox}) {
            const uint32_t layout = Memory::Read32(one + which), root = layout == 0 ? 0 : Memory::Read32(layout + kRootPane);
            const uint32_t pane = root == 0 ? 0 : Find(root);
            if (pane == 0) continue;
            // From the pane's global matrix. Its origin is at the left, and at the top or in the middle of its height.
            // Layouts are 640 wide in any picture, so a wide one stretches them.
            const float x = Memory::ReadFloat32(pane + 0x90), y = Memory::ReadFloat32(pane + 0xA0), scale = Memory::ReadFloat32(pane + 0x84);
            const float stretch = width / 640;
            if (scale <= 0 || x < -320 || x > 300) continue;
            const float down = static_cast<float>(1 - Memory::Read8(pane + 0xBA) / 3) * Memory::ReadFloat32(pane + 0x50) * scale / 2 + (which == kLine ? 4.0f : 0.0f);    // the list's letters are at the bottom of their pane
            return Name{(x + 320) * stretch, 240 - y + down, Memory::ReadFloat32(pane + 0x4C) * scale * stretch, Memory::ReadFloat32(pane + 0xE8) * scale * stretch};
        }
    }
    return {};
}

void Rename(CpuContext* ctx, int player, const std::string& name) {
    using namespace playerlist;
    constexpr uint32_t kPaneName = 0x80815438, kBefore = 0x8041A270, kAfter = kBefore + 0xE, kFontWidth = 0xE8;    // the first is a pointer
    const uint32_t first = Ones();
    const FsGuest::Stack stack(ctx, 0x100);
    uint32_t layout = 0, pane = 0;
    float normal = 0;    // the widest letters of the four names; long names have narrower ones
    for (uint32_t one = first; first != 0 && one < first + 4 * kOneSize; one += kOneSize) {
        const uint32_t line = Memory::Read32(one + kLine), text = line == 0 ? 0 : FsGuest::Call(ctx, 0x8006EB44u, {line, Memory::Read32(kPaneName)});    // get_pane
        if (text == 0) continue;
        normal = std::max(normal, Memory::ReadFloat32(text + kFontWidth));
        if (Memory::Read32(one + kPlayer) == static_cast<uint32_t>(player)) layout = line, pane = text;
    }
    if (pane == 0) return;
    // As PlayerStatusOne::Open does it.
    Memory::WriteFloat32(pane + kFontWidth, normal);
    FsGuest::MakeString(ctx, stack.at(0), name);
    FsGuest::Call(ctx, 0x800DC574u, {layout, Memory::Read32(kPaneName), stack.at(0)});    // SetLayoutAdjustText
    FsGuest::DropString(ctx, stack.at(0));
    if (Memory::ReadFloat32(pane + kFontWidth) > normal) Memory::WriteFloat32(pane + kFontWidth, normal);
    std::string all;
    for (const uint32_t part : {kBefore, kAfter}) {
        for (uint32_t at = part; Memory::Read8(at) != 0 && all.size() < 100; ++at) all += static_cast<char>(Memory::Read8(at));
        if (part == kBefore) all += name;
    }
    FsGuest::WriteText(stack.at(0x10), all);
    FsGuest::Call(ctx, 0x800708B0u, {layout, Memory::Read32(kPaneName), stack.at(0x10), 1});    // Scene::Layout::Obj::SetText
}

} // namespace FsPlayerList
