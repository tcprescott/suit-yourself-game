// More than four layouts, switches that go through any number of them, and music that follows the layout.
//
// The original game keeps a board's layouts in four places and has switches of two or four steps. A community board
// may have dozens of layouts, and says on each switch how many of them it goes through. Its layouts are kept here
// instead. The game only ever looks one up when it stops at a switch, so for that moment the one it needs is put in
// its first place. The meaning of a switch's number is CSMM's (Custom Street Map Manager,
// https://github.com/FortuneStreetModding/csmm-qt, GPL-3.0).
//
// Everything here does nothing unless a community board is being played.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "abi_bridge.h"
#include "boardfile/io.h"
#include "custom_boards.h"
#include "fs_guest.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsBoardLayouts {
namespace {
using namespace FsGuest;

constexpr uint32_t kGameLayouts = 0x80556558, kGameLayoutCount = 4;    // Gm::Board::s_map_data_array
constexpr uint8_t kSwitch = 0x12;                                      // a square type

uint32_t g_memory = 0;              // holds every layout
std::vector<uint32_t> g_layouts;    // where each one is; empty on an original board

void Prepare(CpuContext* ctx) {
    g_layouts.clear();
    if (g_memory != 0) Delete(ctx, g_memory);
    g_memory = 0;
    const CustomBoards::Playing* playing = CustomBoards::Current();
    if (playing == nullptr || playing->layouts.size() < 2) return;

    std::vector<uint8_t> all;
    std::vector<uint32_t> starts;
    for (const boardfile::Board& layout : playing->layouts) {
        std::vector<uint8_t> file = boardfile::writeBoard(layout).bytes;
        // Every layout has the squares of the first, in other places. A shorter one would leave some undefined.
        const size_t wanted = boardfile::gameDataSize(playing->layouts.front().squares.size());
        if (file.empty() || layout.squares.size() < playing->layouts.front().squares.size()) {
            RT_LOG(RT_TAG_RUNTIME) << "custom board: layout " << starts.size() + 1 << " cannot be used" << std::endl;
            if (starts.empty()) return;
            starts.push_back(starts.front());
            continue;
        }
        file.resize(wanted);
        starts.push_back(static_cast<uint32_t>(all.size()));
        all.insert(all.end(), file.begin(), file.end());
    }
    g_memory = New(ctx, static_cast<uint32_t>(all.size()));
    if (g_memory == 0) return;
    for (size_t i = 0; i < all.size(); ++i) Memory::Write8(g_memory + static_cast<uint32_t>(i), all[i]);
    for (const uint32_t start : starts) g_layouts.push_back(g_memory + start);
    for (uint32_t i = 0; i < kGameLayoutCount && i < g_layouts.size(); ++i)
        Memory::Write32(kGameLayouts + i * 4, g_layouts[i]);
}

// The layout that a switch with this number leads to from the current one. 0 stands for 2. A number past the last
// layout, which a few boards have, goes through all of them.
uint32_t After(uint32_t number) {
    const auto count = static_cast<uint32_t>(g_layouts.size());
    const uint32_t steps = std::min(number == 0 ? 2 : number, count);
    return (Memory::Read32(kSwitchState) + 1) % steps;
}

// Lets the game's function `run` go to its first layout, which for that long is the one wanted.
template <typename Run>
void GoTo(uint32_t layout, Run run) {
    const uint32_t first = Memory::Read32(kGameLayouts);
    Memory::Write32(kGameLayouts, g_layouts[layout]);
    run();
    Memory::Write32(kGameLayouts, first);
    Memory::Write32(kSwitchState, layout);
}

// ---- the background ----

// A background can have an animation for each layout, V_MOVE1 and V_STOP1 for the first. The game has the names of
// four. They are changed to those of four others to show these.
constexpr uint32_t kNames = 0x804742C8;    // V_MOVE1 to 4, then V_STOP1 to 4
constexpr uint32_t kShownLayout = 0x42C;   // in Game::GameManager
uint32_t g_firstName = 0;                  // the layout that the first name is for

class Names {
public:
    explicit Names(uint32_t first) : old_(g_firstName) { Show(first); }
    ~Names() { Show(old_); }
    Names(const Names&) = delete;
    Names& operator=(const Names&) = delete;

private:
    static void Show(uint32_t first) {
        static uint32_t original[8];
        if (original[0] == 0)
            for (uint32_t i = 0; i < 8; ++i) original[i] = Memory::Read32(kNames + i * 4);
        g_firstName = first;
        for (uint32_t i = 0; i < 8; ++i) {
            if (first != 0) {
                const std::string name = (i < 4 ? "V_MOVE" : "V_STOP") + std::to_string(first + i % 4 + 1);
                WriteText(g_text + i * 16, name);
            }
            Memory::Write32(kNames + i * 4, first == 0 ? original[i] : g_text + i * 16);
        }
    }
    uint32_t old_;

public:
    static inline uint32_t g_text = 0;    // room for eight names
};

bool ManyLayouts() { return g_layouts.size() > kGameLayoutCount && Names::g_text != 0; }
} // namespace

// Game::GameManager::initBoard()
extern "C" void FS_InitBoard(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800CEEBCu);
    (*next)(ctx);
    if (Names::g_text == 0 && CustomBoards::Current() != nullptr) Names::g_text = New(ctx, 8 * 16);
    Prepare(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00CEEBC, FS_InitBoard, "FS_InitBoard");

// Gm::Board::Load(int, _FRB_FILE const*): the layouts after the first. The game's room for them is too small for
// four large ones.
extern "C" void FS_LoadLayout(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007E3FCu);
    if (CustomBoards::Current() == nullptr) (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007E3FC, FS_LoadLayout, "FS_LoadLayout");

// Gm::Board::StopSwitch(int, int): uses a switch, or goes to a layout if the second number is not below 0. Computer
// players call it to look ahead. Returns the layout before.
extern "C" void FS_StopSwitch(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F0B0u);
    if (g_layouts.empty()) return (*next)(ctx);
    const uint32_t wanted = ctx->gpr[5];
    const uint32_t layout = wanted < g_layouts.size() ? wanted : After(ctx->gpr[4]);
    GoTo(layout, [&] {
        ctx->gpr[5] = 0;
        (*next)(ctx);
    });
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F0B0, FS_StopSwitch, "FS_StopSwitch");

// Gm::Board::StopPlace(int): what the rules do when a player stops on a square, by default their own.
extern "C" void FS_StopPlace(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F198u);
    if (g_layouts.empty()) return (*next)(ctx);
    uint32_t index = ctx->gpr[4];
    if (index >= kPlaceCount) index = Memory::Read32(kPlayers + Memory::Read32(kCurrentPlayer) * kPlayerSize + 0x40C);
    const uint32_t place = kPlaces + index * kPlaceSize;
    if (Memory::Read8(place + kPlaceType) != kSwitch) return (*next)(ctx);
    const uint32_t number = Memory::Read8(place + kPlaceParam);
    GoTo(After(number), [&] {
        Memory::Write32(kSwitchState, number == 4 ? 3 : 1);    // from its last layout, the game goes to its first
        (*next)(ctx);
    });
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F198, FS_StopPlace, "FS_StopPlace");

// Game::GameManager::SetBGSwitch(int, bool): shows the background's animation for a layout and hides the others.
extern "C" void FS_SetBGSwitch(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800D22D4u);
    if (!ManyLayouts()) return (*next)(ctx);
    const uint32_t manager = ctx->gpr[3], layout = ctx->gpr[4] + g_firstName, still = ctx->gpr[5];
    const auto show = [&](uint32_t first) {
        const Names names(first);
        ctx->gpr[3] = manager, ctx->gpr[4] = layout - first, ctx->gpr[5] = still;
        (*next)(ctx);
    };
    for (uint32_t first = 0; first < g_layouts.size(); first += 4)
        if (first != layout / 4 * 4) show(first);
    show(layout / 4 * 4);
    Memory::Write32(manager + kShownLayout, layout);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00D22D4, FS_SetBGSwitch, "FS_SetBGSwitch");

// Game::GameManager::IsBGSwitch(): whether that animation still plays. When it ends, this calls SetBGSwitch.
extern "C" void FS_IsBGSwitch(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800D24A0u);
    if (!ManyLayouts()) return (*next)(ctx);
    const uint32_t manager = ctx->gpr[3], layout = Memory::Read32(manager + kShownLayout);
    if (layout >= g_layouts.size()) return (*next)(ctx);
    const Names names(layout / 4 * 4);
    Memory::Write32(manager + kShownLayout, layout % 4);
    (*next)(ctx);
    Memory::Write32(manager + kShownLayout, layout);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00D24A0, FS_IsBGSwitch, "FS_IsBGSwitch");

// Game::GameManager::ChangeBGM(int, unsigned long): -1 goes back to the board's own music. If that is another track
// than before, because the layout changed, the game only notes it, so it is started here.
extern "C" void FS_ChangeBGM(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800D30FCu);
    const uint32_t manager = ctx->gpr[3];
    const bool own = ctx->gpr[4] == ~0u;
    (*next)(ctx);
    if (!own || g_layouts.empty()) return;
    const uint32_t player = Memory::Read32(manager + 0x2C), wanted = Memory::Read32(manager + 0x38);
    if (player == 0 || Memory::Read32(player + 0x2C) == wanted) return;
    const Stack stack(ctx);
    const uint32_t answer = ctx->gpr[3];
    Call(ctx, 0x8003B364, {player, wanted});    // Game::BgmBase::Play
    ctx->gpr[3] = answer;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00D30FC, FS_ChangeBGM, "FS_ChangeBGM");
} // namespace FsBoardLayouts
