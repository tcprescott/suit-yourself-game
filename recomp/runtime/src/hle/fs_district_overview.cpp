// Districts of seven and eight shops in the overview of the districts.
//
// The original boards have at most six shops in a district, and Game::AreaUI has six boxes for them. It shows none for
// a seventh, and an eighth stops the game. Here the seventh and eighth get boxes of their own, made of the same layout,
// and the row is drawn narrower while the selected district has more than six. With six or less nothing changes.
//
// Known from FortuneStreetFixes (https://github.com/BoIitos/FortuneStreetFixes), whose solution for a
// patched disc is another one. Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF.......
// means 0x8........
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_guest.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace FsDistrictOverview {
namespace {
using namespace FsGuest;

constexpr uint32_t kOwnBoxes = 6, kMoreBoxes = 2, kAllBoxes = kOwnBoxes + kMoreBoxes;

// Game::AreaUI, and Game::UIAreaShopStatus: a box
constexpr uint32_t kManager = 0x30, kBoxes = 0x4C, kBoxSize = 0x48, kSwitchedOn = 0xACC, kLayout = 0xAD0, kSelected = 0xAF0;
constexpr uint32_t kBoxLayout = 0x34;
// Gm::Area
constexpr uint32_t kDistricts = kBoard + 0x2A00, kDistrictSize = 0x78, kMostDistricts = 12;
constexpr uint32_t kShops = 8, kShopCount = 0x10, kDistrictCount = kBoard + 0x5420;
// nw4r::lyt::Pane
constexpr uint32_t kPaneSize = 0xD8, kPaneParent = 0xC, kPanePlace = 0x2C, kPaneScale = 0x44, kPaneNumbersEnd = 0x54,
                   kPaneFlags = 0xBB, kPaneName = 0xBC;

struct More {
    uint32_t memory = 0;    // kMoreBoxes boxes, then as many panes, then the panes' names
    uint32_t box(uint32_t i) const { return memory + i * kBoxSize; }
    uint32_t pane(uint32_t i) const { return memory + kMoreBoxes * kBoxSize + i * kPaneSize; }
    uint32_t name(uint32_t i) const { return memory + kMoreBoxes * (kBoxSize + kPaneSize) + i * 16; }
    uint32_t text() const { return name(kMoreBoxes); }
    static constexpr uint32_t kSize = kMoreBoxes * (kBoxSize + kPaneSize + 16) + 16;
};
std::map<uint32_t, More> g_more;    // by their Game::AreaUI

const More* MoreOf(uint32_t ui) {
    const auto found = g_more.find(ui);
    return found == g_more.end() ? nullptr : &found->second;
}

bool Needed() {
    const auto* playing = CustomBoards::Current();
    if (playing == nullptr) return false;
    for (const auto& layout : playing->layouts) {
        std::map<int, uint32_t> shops;
        for (const auto& square : layout.squares)
            if ((square.type == boardfile::SquareType::Property || square.type == boardfile::SquareType::VacantPlot) && ++shops[square.param] > kOwnBoxes) return true;
    }
    return false;
}

uint32_t FindPane(CpuContext* ctx, uint32_t layout, uint32_t name) { return Call(ctx, 0x8006EB44u, {layout, name}); }    // get_pane
void SetVisible(CpuContext* ctx, uint32_t layout, uint32_t name, bool visible) { Call(ctx, 0x8006F854u, {layout, name, visible}); }
void SetText(CpuContext* ctx, uint32_t layout, uint32_t name, uint32_t text) { Call(ctx, 0x800708B0u, {layout, name, text, 1}); }

// A box plays its appearing (1) or its disappearing (3), as the others do.
void Play(CpuContext* ctx, uint32_t box, uint32_t animation) {
    Call(ctx, Memory::Read32(Memory::Read32(box) + 0xC), {box, animation, 1, 0});
}
void Advance(CpuContext* ctx, uint32_t box, float time) {
    ctx->fpr[1].d = time;
    Call(ctx, Memory::Read32(Memory::Read32(box) + 0x10), {box});
}

constexpr uint32_t kBoxNames = 0x80475AA0u;    // "n_shop01" and so on: the panes that the boxes are in

void Make(CpuContext* ctx, uint32_t ui) {
    More more;
    more.memory = New(ctx, More::kSize);
    if (more.memory == 0) return;
    const Stack stack(ctx);
    const uint32_t layout = Memory::Read32(ui + kLayout);
    const uint32_t like = FindPane(ctx, layout, Memory::Read32(kBoxNames + 4 * (kOwnBoxes - 1)));
    if (like == 0) return Delete(ctx, more.memory);
    WriteText(more.text(), "");
    for (uint32_t i = 0; i < kMoreBoxes; ++i) {
        const uint32_t box = more.box(i), pane = more.pane(i), name = more.name(i);
        WriteText(name, "n_shop0" + std::to_string(kOwnBoxes + i + 1));
        Call(ctx, 0x8036A940u, {pane});    // Pane::Pane()
        for (uint32_t at = kPanePlace; at < kPaneNumbersEnd; at += 4) Memory::Write32(pane + at, Memory::Read32(like + at));
        Memory::Write32(pane + 0xB8, Memory::Read32(like + 0xB8));    // how opaque, where its middle is, and flags
        WriteText(pane + kPaneName, "n_shop0" + std::to_string(kOwnBoxes + i + 1));
        Call(ctx, 0x8036ACD0u, {Memory::Read32(like + kPaneParent), pane});    // AppendChild
        Call(ctx, 0x80114140u, {box});    // UIAreaShopStatus::UIAreaShopStatus()
        Call(ctx, 0x801141ACu, {box, ui, Memory::Read32(ui + kManager), layout, name});    // Create
    }
    g_more[ui] = more;
}

void Remove(CpuContext* ctx, uint32_t ui) {
    const auto found = g_more.find(ui);
    if (found == g_more.end()) return;
    const More more = found->second;
    g_more.erase(found);
    {
        const Stack stack(ctx);
        for (uint32_t i = 0; i < kMoreBoxes; ++i) {
            if (const uint32_t layout = Memory::Read32(more.box(i) + kBoxLayout); layout != 0) Call(ctx, 0x800734DCu, {layout});    // Unlink
            const uint32_t pane = more.pane(i);
            Call(ctx, 0x8036AD20u, {Memory::Read32(pane + kPaneParent), pane});    // RemoveChild
            Call(ctx, 0x8036AB90u, {pane, static_cast<uint32_t>(-1)});             // ~Pane(), which frees nothing
        }
    }
    Delete(ctx, more.memory);
}

// Puts the row's boxes at even distances. The original has 74 between their middles, from -123 on.
void Arrange(CpuContext* ctx, uint32_t ui, const More& more, uint32_t shops) {
    constexpr float kFirst = -123.0f, kApart = 74.0f;
    const bool narrow = shops > kOwnBoxes;
    const float scale = narrow ? static_cast<float>(kOwnBoxes) / static_cast<float>(shops) : 1.0f;
    const float left = kFirst - kApart / 2;
    for (uint32_t i = 0; i < kAllBoxes; ++i) {
        const uint32_t pane = i < kOwnBoxes ? FindPane(ctx, Memory::Read32(ui + kLayout), Memory::Read32(kBoxNames + i * 4)) : more.pane(i - kOwnBoxes);
        if (pane == 0) continue;
        Memory::WriteFloat32(pane + kPanePlace, left + (static_cast<float>(i) + 0.5f) * kApart * scale);
        Memory::WriteFloat32(pane + kPaneScale, scale);
        Memory::WriteFloat32(pane + kPaneScale + 4, scale);
    }
}

void ShowNumber(CpuContext* ctx, uint32_t layout, uint32_t pane, int32_t number, uint32_t message, uint32_t word) {
    const Stack stack(ctx, 0x40);
    const uint32_t out = stack.at(0), environment = stack.at(0x10);
    for (uint32_t i = 0; i < 10; ++i) Memory::Write32(environment + i * 4, 0xFFFFFFFFu);
    number = std::clamp(number, -9999, 99999);
    Call(ctx, 0x800F7BE4u, {out, static_cast<uint32_t>(number), message, word, environment});    // uitext::get_num_string
    const bool elsewhere = Memory::Read32(out) >> 31 != 0;
    SetText(ctx, layout, pane, elsewhere ? Memory::Read32(out + 8) : out + 1);
    DropString(ctx, out);
}

// What Game::AreaUI::exec does for each of its six boxes.
void Fill(CpuContext* ctx, uint32_t box, uint32_t place, uint32_t empty) {
    constexpr uint32_t kPanes = 0x80419350u;    // the names of a box's panes: 1 and 2 have the owner's colour, 3 to 5 are texts
    constexpr uint32_t kShopPictures = 0x80475AB8u, kShopPictureCount = 7;
    constexpr uint32_t kPrice = 0x8041970Fu, kFee = 0x80419715u, kInvest = 0x80419722u;    // words in the messages
    const uint32_t layout = Memory::Read32(box + kBoxLayout), owner = Memory::Read32(place + 0x20);
    const auto pane = [](uint32_t i) { return Memory::Read32(kPanes + i * 4); };
    Call(ctx, 0x800DD290u, {FindPane(ctx, layout, pane(2)), owner});    // SetLayoutPlayerColorN
    Call(ctx, 0x800DCF48u, {FindPane(ctx, layout, pane(1)), owner});    // SetLayoutPlayerColorFrame
    const auto value = static_cast<int32_t>(Memory::Read32(place + 0x2C));
    ShowNumber(ctx, layout, pane(3), value, 0xBF6, kPrice);
    const auto size = static_cast<int8_t>(Memory::Read8(place + 0x4E));
    for (int i = 0; i < static_cast<int>(kShopPictureCount); ++i) {
        const uint32_t name = Memory::Read32(kShopPictures + static_cast<uint32_t>(i) * 4);
        SetVisible(ctx, layout, name, i == size);
        if (i == size) Call(ctx, 0x800DD8D8u, {FindPane(ctx, layout, name), owner});    // SetLayoutPlayerVertexColor
    }
    if (Memory::Read8(place + kPlaceType) == 0x34) SetText(ctx, layout, pane(4), empty);
    else ShowNumber(ctx, layout, pane(4), static_cast<int32_t>(Memory::Read32(place + 0x40)), 0xBF7, kFee);
    if (static_cast<int32_t>(owner) < 0) SetText(ctx, layout, pane(5), empty);
    else ShowNumber(ctx, layout, pane(5), std::max(static_cast<int32_t>(Memory::Read32(place + 0x44)) - value, 0), 0xBF8, kInvest);
}
} // namespace

// Game::AreaUI::AreaUI(task, manager, int)
extern "C" void FS_DistrictOverview(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80111B34u);
    const uint32_t ui = ctx->gpr[3];
    (*next)(ctx);
    if (Needed()) Make(ctx, ui);
    ctx->gpr[3] = ui;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0111B34, FS_DistrictOverview, "FS_DistrictOverview");

// Game::AreaUI::~AreaUI()
extern "C" void FS_DistrictOverviewEnds(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8011254Cu);
    const uint32_t ui = ctx->gpr[3], how = ctx->gpr[4];
    Remove(ctx, ui);
    ctx->gpr[3] = ui, ctx->gpr[4] = how;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF011254C, FS_DistrictOverviewEnds, "FS_DistrictOverviewEnds");

// The rows of numbers that the tutorial marks in all boxes: Game::AreaUI::HighlightOn(row, help) and HighlightOff()
namespace {
void Mark(CpuContext* ctx, const More& more, uint32_t row, bool on) {
    const Stack stack(ctx);
    const uint32_t name = Memory::Read32(ctx->gpr[13] - 0x7838 + row * 4);
    for (uint32_t i = 0; i < kMoreBoxes; ++i) SetVisible(ctx, Memory::Read32(more.box(i) + kBoxLayout), name, on);
}
} // namespace
extern "C" void FS_MarkShopRow(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801127F8u);
    const uint32_t ui = ctx->gpr[3], row = ctx->gpr[4];
    (*next)(ctx);
    if (const More* more = MoreOf(ui); more != nullptr && row < 2) Mark(ctx, *more, row, true);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01127F8, FS_MarkShopRow, "FS_MarkShopRow");
extern "C" void FS_UnmarkShopRows(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801128D0u);
    const uint32_t ui = ctx->gpr[3];
    (*next)(ctx);
    if (const More* more = MoreOf(ui))
        for (const uint32_t row : {0u, 1u}) Mark(ctx, *more, row, false);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01128D0, FS_UnmarkShopRows, "FS_UnmarkShopRows");

// Game::AreaUI::Open(mode) and StartClose()
extern "C" void FS_OpenDistrictOverview(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8011295Cu);
    const uint32_t ui = ctx->gpr[3];
    (*next)(ctx);
    if (const More* more = MoreOf(ui)) {
        const Stack stack(ctx);
        for (uint32_t i = 0; i < kMoreBoxes; ++i) Play(ctx, more->box(i), 1);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF011295C, FS_OpenDistrictOverview, "FS_OpenDistrictOverview");
extern "C" void FS_CloseDistrictOverview(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801132D4u);
    const uint32_t ui = ctx->gpr[3];
    (*next)(ctx);
    if (const More* more = MoreOf(ui)) {
        const Stack stack(ctx);
        for (uint32_t i = 0; i < kMoreBoxes; ++i) Play(ctx, more->box(i), 3);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF01132D4, FS_CloseDistrictOverview, "FS_CloseDistrictOverview");

// Game::AreaUI::exec(), once a frame. The game may only see the shops that it has boxes for.
extern "C" void FS_RunDistrictOverview(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80113478u);
    const uint32_t ui = ctx->gpr[3];
    if (MoreOf(ui) == nullptr || Memory::Read32(ui + kSwitchedOn) == 0) return (*next)(ctx);
    std::array<uint32_t, kMostDistricts> counts{};
    for (uint32_t i = 0; i < kMostDistricts; ++i) {
        const uint32_t count = kDistricts + i * kDistrictSize + kShopCount;
        counts[i] = Memory::Read32(count);
        if (counts[i] > kOwnBoxes) Memory::Write32(count, kOwnBoxes);
    }
    // As the game counts it: how many sixtieths of a second passed.
    const float time = Memory::ReadFloat32(ctx->gpr[2] - 0x6748) * Memory::ReadFloat32(Memory::Read32(ctx->gpr[13] - 0x58A0) + 0xC);
    (*next)(ctx);
    for (uint32_t i = 0; i < kMostDistricts; ++i) Memory::Write32(kDistricts + i * kDistrictSize + kShopCount, counts[i]);
    const More* more = MoreOf(ui);    // it may have closed for good
    const uint32_t selected = more == nullptr ? 0 : Memory::Read32(ui + kSelected);
    if (more == nullptr || selected >= std::min(Memory::Read32(kDistrictCount), kMostDistricts)) return;
    const uint32_t shops = std::min(counts[selected], kAllBoxes);
    const Stack stack(ctx);
    Arrange(ctx, ui, *more, shops);
    for (uint32_t i = 0; i < kMoreBoxes; ++i) {
        const uint32_t number = kOwnBoxes + i, flags = more->pane(i) + kPaneFlags;
        const bool shown = number < shops;
        Memory::Write8(flags, static_cast<uint8_t>((Memory::Read8(flags) & ~1u) | (shown ? 1u : 0u)));
        Advance(ctx, more->box(i), time);
        if (shown) {
            const uint32_t place = Memory::Read8(kDistricts + selected * kDistrictSize + kShops + number);
            if (place < kPlaceCount) Fill(ctx, more->box(i), kPlaces + place * kPlaceSize, more->text());
        }
        Advance(ctx, more->box(i), time);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF0113478, FS_RunDistrictOverview, "FS_RunDistrictOverview");

} // namespace FsDistrictOverview
