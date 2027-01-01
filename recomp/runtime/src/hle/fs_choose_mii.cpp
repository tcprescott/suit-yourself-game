// "Make a new Mii" on the game's own "Choose a Mii" screen: one more tile after the player's Miis, which opens the
// Mii maker. The screen also follows changes made while it is open, so a new Mii can be picked right away.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>

#include "abi_bridge.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace FsChooseMii {
namespace {
// Game::MiiSelectUI. Its list holds a slot of the Mii database and a tab for every Mii, eight bytes each.
constexpr uint32_t kState = 0x30, kOpened = 0, kWaiting = 0xCC1;    // in Exec_Active; kWaiting: for a button
constexpr uint32_t kIcons = 0x54;                       // six columns of two
constexpr uint32_t kView = 0x84, kColumn = 0xA0, kRow = 0xA4, kTab = 0xB0, kPage = 0xB8;
constexpr uint32_t kList = 0xBC, kCount = 0xC0, kCapacity = 0xC4;
constexpr uint32_t kColumns = 6, kRows = 2, kIconsPerPage = kColumns * kRows;
// Game::CharacterSelectIcon
constexpr uint32_t kFace = 0x184, kKind = 0x188;
constexpr uint32_t kNoMii = 0xFFFFFFFFu, kNewMii = 100;  // kinds; kNewMii is ours, the game has 0 to 4

// Our picture and texts, in one piece of the game's memory that is never given back.
constexpr int kPictureSize = 128;
constexpr uint32_t kTexture = kPictureSize * kPictureSize * 4, kName = kTexture + 0x40, kHelp = kName + 0x40,
                   kMemorySize = kHelp + 0x60;
uint32_t g_memory = 0;

CpuContext* g_cpu = nullptr;    // while a hook runs
unsigned g_listed = 0;          // the changes that the list has

uint32_t Call(uint32_t address, std::initializer_list<uint32_t> whole) {
    const uint32_t lr = g_cpu->lr, sp = g_cpu->gpr[1];
    std::size_t i = 3;
    for (const uint32_t argument : whole) g_cpu->gpr[i++] = argument;
    g_cpu->fpr[1].d = 0.0;   // the only fraction that any of them takes
    InvokeIndirectCpu(address, g_cpu);
    g_cpu->gpr[1] = sp;
    g_cpu->lr = lr;
    return g_cpu->gpr[3];
}

uint32_t Icon(uint32_t screen, uint32_t column, uint32_t row) {
    return Memory::Read32(screen + kIcons + column * 8 + row * 4);
}

// Adds a line to the list for the tile. It stays behind the last Mii, and counts for the number of pages.
void AddToList(uint32_t screen) {
    const uint32_t count = Memory::Read32(screen + kCount), capacity = Memory::Read32(screen + kCapacity);
    if (count >= capacity) {
        const uint32_t bigger = Call(0x800084D8u, {(count + kIconsPerPage) * 8});        // operator new
        if (bigger == 0) return;
        const uint32_t old = Memory::Read32(screen + kList);
        for (uint32_t i = 0; i < count * 8; i += 4) Memory::Write32(bigger + i, Memory::Read32(old + i));
        Memory::Write32(screen + kList, bigger);
        Memory::Write32(screen + kCapacity, count + kIconsPerPage);
        if (old != 0) Call(0x80008520u, {old});                                           // operator delete
    }
    const uint32_t line = Memory::Read32(screen + kList) + count * 8;
    Memory::Write32(line, kNoMii);
    Memory::Write32(line + 4, 0);
    Memory::Write32(screen + kCount, count + 1);
    // The arrows for more pages, which the game showed or hid without the tile.
    for (const uint32_t arrow : {0x8Cu, 0x90u})
        Call(0x8016C51Cu, {Memory::Read32(screen + arrow), count + 1 > kIconsPerPage});     // Show
}

// Whether the list ends with the tile.
bool HasTile(uint32_t screen) {
    const uint32_t count = Memory::Read32(screen + kCount);
    return count != 0 && Memory::Read32(screen + kTab) == 0 &&
           Memory::Read32(Memory::Read32(screen + kList) + (count - 1) * 8) == kNoMii;
}

// A head and shoulders with a plus sign: how much of a point is covered by each of its three parts.
struct Cover { float person, badge, plus; };
Cover PictureAt(float x, float y) {
    const auto inside = [](float distance) { return std::clamp(0.5f - distance, 0.0f, 1.0f); };
    const auto circle = [&](float cx, float cy, float radius) { return std::hypot(x - cx, y - cy) - radius; };
    const auto bar = [&](float halfWidth, float halfHeight) {
        return std::max(std::fabs(x - 90.0f) - halfWidth, std::fabs(y - 88.0f) - halfHeight);
    };
    const float shoulders = std::max(std::hypot((x - 58.0f) / 40.0f, (y - 112.0f) / 34.0f) * 34.0f - 34.0f, y - 112.0f);
    const float person = std::min(circle(58.0f, 46.0f, 26.0f), shoulders);
    return {inside(std::max(person, -circle(90.0f, 88.0f, 29.0f))), inside(circle(90.0f, 88.0f, 25.0f)),
            inside(std::min(bar(15.0f, 4.0f), bar(4.0f, 15.0f)))};
}

// A std::string: a flag with the room it has, its length, and where the characters are.
void WriteText(uint32_t at, std::string_view words) {
    const auto length = static_cast<uint32_t>(words.size());
    Memory::Write32(at, 0x80000000u | (length + 1));
    Memory::Write32(at + 4, length);
    Memory::Write32(at + 8, at + 12);
    for (uint32_t i = 0; i < length; ++i) Memory::Write8(at + 12 + i, static_cast<uint8_t>(words[i]));
    Memory::Write8(at + 12 + length, 0);
}

// Puts the picture and the texts in the game's memory. False when there is no room.
bool Prepare() {
    if (g_memory != 0) return true;
    g_memory = Call(0x8000D474u, {kMemorySize});    // Memory::memalign32
    if (g_memory == 0) return false;
    // RGBA8: tiles of 4 by 4, first their alpha and red, then their green and blue.
    for (int y = 0; y < kPictureSize; ++y) {
        for (int x = 0; x < kPictureSize; ++x) {
            const Cover cover = PictureAt(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            const float alpha = std::max(cover.person, cover.badge);
            const auto channel = [&](float person, float badge) {
                const float color = std::lerp(std::lerp(person, badge, cover.badge), 255.0f, cover.plus);
                return static_cast<uint8_t>(std::lround(color));
            };
            const uint32_t tile = g_memory + static_cast<uint32_t>((y / 4 * (kPictureSize / 4) + x / 4) * 64);
            const uint32_t at = tile + static_cast<uint32_t>((y % 4 * 4 + x % 4) * 2);
            Memory::Write8(at, static_cast<uint8_t>(std::lround(alpha * 255.0f)));
            Memory::Write8(at + 1, channel(214.0f, 46.0f));
            Memory::Write8(at + 32, channel(228.0f, 160.0f));
            Memory::Write8(at + 33, channel(240.0f, 67.0f));
        }
    }
    Call(0x802AECF0u, {g_memory + kTexture, g_memory, kPictureSize, kPictureSize, 6, 0, 0, 0});     // GXInitTexObj
    WriteText(g_memory + kName, "Make a new Mii");
    WriteText(g_memory + kHelp, "Open the Mii maker to create your own Mii.");
    return true;
}

// Makes the icon after the last Mii, which the game left empty, ours.
void DrawTile(uint32_t screen) {
    const uint32_t position = Memory::Read32(screen + kCount) - 1;
    if (position / kIconsPerPage != Memory::Read32(screen + kPage)) return;
    if (!Prepare()) return;
    const uint32_t cell = position % kIconsPerPage;
    const uint32_t icon = Icon(screen, cell % kColumns, cell / kColumns);
    Memory::Write32(icon + kKind, kNewMii);
    const uint32_t pane = Memory::Read32(Memory::Read32(icon + kFace) + 0x30);
    Memory::Write8(pane + 0xBB, static_cast<uint8_t>(Memory::Read8(pane + 0xBB) | 1));  // visible
    Call(0x800DD638u, {pane, g_memory + kTexture});                                          // SetLayoutPlayerPicture
}

void Select(uint32_t screen, uint32_t column, uint32_t row) { Call(0x8022CC9Cu, {screen, column, row}); }

// Lists the Miis again after a change, and goes to the one that was just made or changed.
void Refresh(uint32_t screen) {
    const int saved = FsMiis::LatestChanges().savedSlot;
    uint32_t column = 0, row = Memory::Read32(screen + kRow) < kRows ? 0 : Memory::Read32(screen + kRow);
    Call(0x8022BBF4u, {screen});                                                        // CalcFaceInfo
    const uint32_t list = Memory::Read32(screen + kList), count = Memory::Read32(screen + kCount);
    for (uint32_t i = 0; saved >= 0 && i < count; ++i) {
        if (Memory::Read32(list + i * 8) != static_cast<uint32_t>(saved)) continue;
        Memory::Write32(screen + kPage, i / kIconsPerPage);
        column = i % kColumns;
        row = i % kIconsPerPage / kColumns;
    }
    Call(0x8022C29Cu, {screen});                                                        // UpdateFaceIcon
    Select(screen, column, row);
}

bool OnTile(uint32_t screen) {
    const uint32_t column = Memory::Read32(screen + kColumn), row = Memory::Read32(screen + kRow);
    return column < kColumns && row < kRows && Memory::Read32(Icon(screen, column, row) + kKind) == kNewMii;
}

} // namespace

// CalcFaceInfo() lists the Miis of the selected tab. Give the game the latest ones first.
extern "C" void FS_CalcFaceInfo(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8022BBF4u);
    g_cpu = ctx;
    const uint32_t screen = ctx->gpr[3];
    g_listed = FsMiis::LatestChanges().count;
    FsMiis::UpdateGame();
    (*next)(ctx);
    if (Memory::Read32(screen + kTab) == 0 && Call(0x800B2FF4u, {}) == 0) AddToList(screen);    // Mii::IsLoadfail
}
REGISTER_NATIVE_WRAPPER_AS(0xF022BBF4, FS_CalcFaceInfo, "FS_CalcFaceInfo");

// CanSelectMii(bool guests) keeps players without Miis out of the screen when guests aren't offered there. With the
// tile there is always something to choose.
extern "C" void FS_CanSelectMii(CpuContext* ctx) {
    g_cpu = ctx;
    ctx->gpr[3] = Call(0x800B2FF4u, {}) == 0;    // Mii::IsLoadfail
}
REGISTER_NATIVE_WRAPPER_AS(0xF022C1F0, FS_CanSelectMii, "FS_CanSelectMii");

// The "Change Mii" button looks for a Mii that no saved game uses: it asks how many there are and then looks each one up.
// Those two calls, and only those, are answered so that it always opens the screen. The same search when a guest's saved
// game is opened (0x8016A9C0) must stay as it is: it decides whether to ask "Change Mii?" every time.
extern "C" void FS_GetOfficialNum(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800B3008u);
    const bool changing = ctx->lr == 0x80169D08u;
    (*next)(ctx);
    if (changing && ctx->gpr[3] == 0) ctx->gpr[3] = 1;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00B3008, FS_GetOfficialNum, "FS_GetOfficialNum");

extern "C" void FS_SearchUserData(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800136F8u);
    if (ctx->lr == 0x80169D28u) {
        ctx->gpr[3] = 0xFFFFFFFFu;    // not used by a saved game
        return;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00136F8, FS_SearchUserData, "FS_SearchUserData");

// UpdateFaceIcon() fills the icons of the current page.
extern "C" void FS_UpdateFaceIcon(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8022C29Cu);
    g_cpu = ctx;
    const uint32_t screen = ctx->gpr[3];
    const bool tile = HasTile(screen);
    const uint32_t count = Memory::Read32(screen + kCount);
    if (tile) Memory::Write32(screen + kCount, count - 1);
    (*next)(ctx);
    if (!tile) return;
    Memory::Write32(screen + kCount, count);
    DrawTile(screen);
}
REGISTER_NATIVE_WRAPPER_AS(0xF022C29C, FS_UpdateFaceIcon, "FS_UpdateFaceIcon");

// Select(int column, int row) moves to an icon, or to the last one before it that isn't empty, and shows its player.
extern "C" void FS_SelectMii(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8022CC9Cu);
    g_cpu = ctx;
    const uint32_t screen = ctx->gpr[3], row = ctx->gpr[5];
    uint32_t column = ctx->gpr[4];
    if (row < kRows && column < kColumns) {
        while (column > 0 && Memory::Read32(Icon(screen, column, row) + kKind) == kNoMii) --column;
        if (Memory::Read32(Icon(screen, column, row) + kKind) == kNewMii) {
            Memory::Write32(screen + kColumn, column);
            Memory::Write32(screen + kRow, row);
            Call(0x8022CE88u, {screen});                                // UpdateSelect
            Call(0x80222770u, {Memory::Read32(screen + kView), 3});     // SetViewMode: nobody
            Call(0x80222B40u, {Memory::Read32(screen + kView), g_memory + kName});    // SetName
            Call(0x80167D34u, {Memory::Read32(screen + 0x48), g_memory + kHelp});     // SetLineHelp
            return;
        }
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF022CC9C, FS_SelectMii, "FS_SelectMii");

// Exec_Active() runs once a frame while the screen is open.
extern "C" void FS_ChooseMiiActive(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8022CF98u);
    g_cpu = ctx;
    const uint32_t screen = ctx->gpr[3];
    static int pause = 0;
    bool rest = false;
    // Where guests are offered too, the screen opens with the tab selected, where A does nothing. Start on the first icon
    // instead. The game goes back to the tab if that is empty.
    if (Memory::Read32(screen + kState) == kOpened && Memory::Read32(screen + kRow) == kRows) Memory::Write32(screen + kRow, 0);
    if (Memory::Read32(screen + kState) == kWaiting) {
        if (FsMiiMaker::IsOpen()) {
            pause = 5;      // so that the press that closes it does nothing here
            rest = true;
        } else if (pause > 0) {
            --pause;
            rest = true;
        } else if (Memory::Read32(screen + kTab) == 0 && FsMiis::LatestChanges().count != g_listed) {
            Refresh(screen);
        } else if (OnTile(screen) && Call(0x8016C68Cu, {screen, 0, 0, 0}) != 0) {      // IsPress: A
            Call(0x8003CAD0u, {screen, 1});                                            // PlaySE
            FsMiiMaker::Open(std::nullopt);
            rest = true;
        }
    }
    // In a state it doesn't know, the game only keeps the icons in their places.
    if (rest) Memory::Write32(screen + kState, 0xFFFF);
    ctx->gpr[3] = screen;
    (*next)(ctx);
    if (rest) Memory::Write32(screen + kState, kWaiting);
}
REGISTER_NATIVE_WRAPPER_AS(0xF022CF98, FS_ChooseMiiActive, "FS_ChooseMiiActive");
} // namespace FsChooseMii
