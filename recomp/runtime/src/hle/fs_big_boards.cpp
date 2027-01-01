// What the original game gets wrong on boards with 88 to 128 squares or with many crossings. The district overview is
// in fs_district_overview.cpp, and quick saves are in fs_big_saves.cpp.
//
// The original boards have at most 86 squares, and the game made room for little more. Which limits there are is known
// from FortuneStreetFixes (https://github.com/BoIitos/FortuneStreetFixes); nothing of its code is used.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_guest.h"
#include "guest_function_imports.h"
#include "memory.h"
#include "runtime_log.h"

namespace FsBigBoards {
namespace {
using namespace FsGuest;

uint32_t Squares() { return std::min(Memory::Read32(kPlaceNum), kPlaceCount); }

// ---- the way to the bank ----

struct Step {
    uint8_t square;
    int8_t from;
    uint8_t suits;
};

bool IsSquare(int number) { return number >= 0 && number < static_cast<int>(kPlaceCount); }

// Gm::Place::GetNextPlace(out, from, false): where a player can go on from a square, except to a square that can only
// be reached by an event.
int NextSquares(uint32_t square, int from, std::array<int, 12>& out) {
    constexpr uint32_t kWays = 8;
    const uint32_t place = kPlaces + square * kPlaceSize;
    const auto way = [&](uint32_t i) { return static_cast<int>(static_cast<int8_t>(Memory::Read8(place + kWays + i))); };
    int count = 0;
    const auto add = [&](int to) {
        if (!IsSquare(to)) return;
        const uint32_t type = Memory::Read8(kPlaces + static_cast<uint32_t>(to) * kPlaceSize + kPlaceType);
        if (type >= 0x21 && type <= 0x23) return;
        if (std::find(out.begin(), out.begin() + count, to) == out.begin() + count) out[static_cast<size_t>(count++)] = to;
    };
    if (IsSquare(from))
        for (uint32_t i = 0; i < 16; i += 4)
            if (way(i) == from) {
                for (uint32_t j = 1; j < 4; ++j) add(way(i + j));
                return count;
            }
    for (uint32_t i = 0; i < 16; i += 4)
        if (IsSquare(way(i)))
            for (uint32_t j = 1; j < 4; ++j) add(way(i + j));
    return count;
}

// The fewest squares to the bank with all four suits collected on the way. The game follows every way to its end one
// after another, which takes twice as long with each crossing, and gives up when 128 are open. This goes one square
// further on all of them at once, and never twice through the same square with the same suits.
int StepsToSalary(uint32_t start, int cameFrom, uint32_t suits, int cards) {
    constexpr uint32_t kBank = 1, kSuit = 3, kChangingSuit = 7;
    const int most = static_cast<int>(Squares()) + 10;
    std::vector<bool> seen(kPlaceCount * (kPlaceCount + 1) * 16);
    const auto first = [&](const Step& step) {
        auto there = seen[(step.square * (kPlaceCount + 1) + static_cast<uint32_t>(step.from + 1)) * 16 + step.suits];
        const bool isFirst = !there;
        there = true;
        return isFirst;
    };
    if (start >= kPlaceCount) return most;
    std::vector<Step> now{{static_cast<uint8_t>(start), static_cast<int8_t>(IsSquare(cameFrom) ? cameFrom : -1), static_cast<uint8_t>(suits & 15)}}, then;
    for (int steps = 0; steps < most && !now.empty(); ++steps) {
        then.clear();
        for (Step step : now) {
            const uint32_t type = Memory::Read8(kPlaces + step.square * kPlaceSize + kPlaceType);
            if (type >= kSuit && type < kSuit + 4) step.suits |= static_cast<uint8_t>(1u << (type - kSuit));
            // A suit that changes will be another one by the time a player from far away gets there.
            if (type >= kChangingSuit && type < kChangingSuit + 4 && steps <= 3) step.suits |= static_cast<uint8_t>(1u << (type - kChangingSuit));
            if (type == kBank && __builtin_popcount(step.suits) + cards >= 4) return steps;
            std::array<int, 12> next{};
            const int count = NextSquares(step.square, step.from, next);
            for (int i = 0; i < count; ++i) {
                const Step to{static_cast<uint8_t>(next[static_cast<size_t>(i)]), static_cast<int8_t>(step.square), step.suits};
                if (first(to)) then.push_back(to);
            }
        }
        now.swap(then);
    }
    return most;
}
} // namespace

// Ai::Player::CalcDistance4Salary(square, from, suits, suit cards)
extern "C" void FS_StepsToSalary(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009CD30u);
    static const bool compare = std::getenv("FS_TEST_BIG_BOARDS") != nullptr;
    if (CustomBoards::Current() == nullptr && !compare) return (*next)(ctx);
    const uint32_t square = ctx->gpr[4], suits = ctx->gpr[6];
    const int from = static_cast<int8_t>(ctx->gpr[5]), cards = static_cast<int8_t>(ctx->gpr[7]);
    const int steps = StepsToSalary(square, from, suits, cards);
    if (compare) {
        (*next)(ctx);
        RT_LOG(RT_TAG_RUNTIME) << "Steps to the bank from " << square << " (" << from << "), suits " << suits << "+" << cards << ": "
                               << steps << ", the game says " << static_cast<int32_t>(ctx->gpr[3]) << std::endl;
    }
    ctx->gpr[3] = static_cast<uint32_t>(steps);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009CD30, FS_StepsToSalary, "FS_StepsToSalary");

// Ai::Player::SearchRoute(memory, node, dice, depth): makes a tree of all the ways a roll can lead. With too many
// crossings its memory is full, and the game writes to address 0. Here a branch ends while there is still room for all
// that the branches it belongs to may add.
extern "C" void FS_SearchRoute(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009D0F8u);
    constexpr uint32_t kNodeSize = 0x64;
    const uint32_t memory = ctx->gpr[4], node = ctx->gpr[5], dice = ctx->gpr[6], depth = ctx->gpr[7];
    if (CustomBoards::Current() != nullptr) {
        const uint32_t end = Memory::Read32(memory + 4), used = Memory::Read32(memory + 8);
        const uint32_t room = end > used ? (end - used) / kNodeSize : 0;
        if (room < 4 + 3 * std::min(depth, 64u)) {
            Memory::Write16(node + 0x56, static_cast<uint16_t>(dice));
            Memory::Write16(node + 0x58, static_cast<uint16_t>(depth));
            return;
        }
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009D0F8, FS_SearchRoute, "FS_SearchRoute");

// Game::GameInputCpu::procNumber(answer, number): a computer player enters a number digit by digit. One with more
// digits than there are places was never done.
extern "C" void FS_ComputerEntersNumber(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800AE4D4u);
    const uint32_t input = ctx->gpr[3], answer = ctx->gpr[4];
    auto number = static_cast<int32_t>(ctx->gpr[5]);
    uint32_t places;
    {
        const Stack stack(ctx);
        places = Memory::Read32(Call(ctx, 0x800BED9Cu, {Memory::Read32(input + 0x40)}) + 0xBCu);    // GetGameNumberUI
    }
    if (places >= 1 && places <= 9) {
        int32_t most = 1;
        for (uint32_t i = 0; i < places; ++i) most *= 10;
        number = std::min(number, most - 1);
    }
    ctx->gpr[3] = input, ctx->gpr[4] = answer, ctx->gpr[5] = static_cast<uint32_t>(number);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00AE4D4, FS_ComputerEntersNumber, "FS_ComputerEntersNumber");

// ---- what is drawn ----

// Scene::Board::Init(task, objects, objects): the scene shows at most this many things at once, and leaves out the
// rest. The game says 400 for both.
extern "C" void FS_BoardSceneInit(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80128BDCu);
    if (CustomBoards::Current() != nullptr && Squares() > 80)
        for (const int reg : {4, 5}) ctx->gpr[reg] = std::max(ctx->gpr[reg], 1024u);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0128BDC, FS_BoardSceneInit, "FS_BoardSceneInit");

// Game::MiniMapMap::MiniMapMap(task, resources): keeps six bytes per square, with room for 80, and wrote those of the
// others over whatever comes next. Here it makes them for no square, and gets a larger room afterwards. It always does:
// the map in the choice of boards is made once, and shows every board that is chosen after that.
extern "C" void FS_MiniMapMap(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800AFE34u);
    constexpr uint32_t kEntry = 6, kEntries = 0x30;
    const uint32_t map = ctx->gpr[3], squares = Memory::Read32(kPlaceNum);
    if (squares > kPlaceCount) return (*next)(ctx);
    Memory::Write32(kPlaceNum, 0);
    (*next)(ctx);
    Memory::Write32(kPlaceNum, squares);
    {
        const Stack stack(ctx);
        Call(ctx, 0x8000859Cu, {Memory::Read32(map + kEntries)});    // operator delete[]
        const uint32_t entries = Call(ctx, 0x80008568u, {kPlaceCount * kEntry});    // operator new[]
        Memory::Write32(map + kEntries, entries);
        for (uint32_t i = 0; i < squares; ++i) {
            const uint32_t place = kPlaces + i * kPlaceSize, entry = entries + i * kEntry;
            Memory::Write32(entry, Memory::Read32(place + 2));    // where it is
            Memory::Write8(entry + 4, Memory::Read8(place + kPlaceType));
            Memory::Write8(entry + 5, Memory::Read8(place + 0x23));    // the owner
        }
    }
    ctx->gpr[3] = map;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00AFE34, FS_MiniMapMap, "FS_MiniMapMap");

// nw4r::g3d::ScnMdlSimple::Construct and ScnMdl::Construct(allocator, size, model, ...): a model on the board. They
// come from 3 MB of their own, and nothing looks whether there was room. More models get memory from the rest.
namespace {
template <typename Next>
void MakeModel(CpuContext* ctx, Next next) {
    constexpr uint32_t kModels = 0x804AC6D8u, kAnywhere = 0x804AC6C8u;    // Memory::Wii::Allocator4NW() and Allocator()
    std::array<uint32_t, 6> arguments;
    for (uint32_t i = 0; i < arguments.size(); ++i) arguments[i] = ctx->gpr[3 + i];
    const uint32_t model = Memory::Read32(arguments[2]);
    const auto lr = ctx->lr;
    (*next)(ctx);
    if (ctx->gpr[3] != 0 || model == 0 || arguments[0] != kModels) return;
    for (uint32_t i = 1; i < arguments.size(); ++i) ctx->gpr[3 + i] = arguments[i];
    ctx->gpr[3] = kAnywhere;
    ctx->lr = lr;
    (*next)(ctx);
}
} // namespace
extern "C" void FS_MakeSimpleModel(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80363A80u);
    MakeModel(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0363A80, FS_MakeSimpleModel, "FS_MakeSimpleModel");
extern "C" void FS_MakeModel(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80366110u);
    MakeModel(ctx, next);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0366110, FS_MakeModel, "FS_MakeModel");

// Scene::Layout::Manager::SetExtraFont(layout, name): each layout made from the same file adds the font to that file's
// list once more, 16 bytes that stay for as long as the file does. Once is enough.
extern "C" void FS_SetExtraFont(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8006C928u);
    constexpr uint32_t kFonts = 0xBC, kFontCount = 0xC0, kFont = 16;    // in Scene::Layout::ResourceHolder
    const uint32_t file = Memory::Read32(ctx->gpr[4] + 0x48);
    const uint32_t before = file == 0 ? 0 : Memory::Read32(file + kFontCount);
    (*next)(ctx);
    if (file == 0 || Memory::Read32(file + kFontCount) != before + 1) return;
    const uint32_t fonts = Memory::Read32(file + kFonts), last = fonts + before * kFont;
    bool again = false;
    for (uint32_t i = 0; i < before && !again; ++i) again = Memory::Read32(fonts + i * kFont) == Memory::Read32(last);
    if (!again) return;
    Memory::Write32(file + kFontCount, before);
    const Stack stack(ctx);
    for (const uint32_t counted : {4u, 12u})    // the two shared pointers in it
        if (const uint32_t count = Memory::Read32(last + counted); count != 0) Call(ctx, 0x80007480u, {count});    // release
}
REGISTER_NATIVE_WRAPPER_AS(0xF006C928, FS_SetExtraFont, "FS_SetExtraFont");

} // namespace FsBigBoards
