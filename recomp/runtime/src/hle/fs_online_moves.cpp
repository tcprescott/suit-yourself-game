#include "fs_online_moves.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

#include "fs_guest.h"
#include "memory.h"

namespace OnlineMoves {
namespace {
constexpr uint32_t kProgress = 0x80817708;                                      // Game::GameProgress::Get()
constexpr uint32_t kOwner = 0x40, kAct = 0x28, kValue = 0x34, kSecond = 0x38;    // in Game::GameInputUI
constexpr uint8_t kNothing = 0x2D, kOk = 1, kCancel = 2, kLeave = 3, kGo = 4, kSquare = 0xD, kDistrict = 0x10, kStep = 0x11, kLine = 0x1D;    // Game::EN_PSSD_ACT

int32_t Int(uint32_t at) { return static_cast<int32_t>(Memory::Read32(at)); }
uint32_t Item(uint32_t list, int32_t i) { return list + static_cast<uint32_t>(i) * 4; }

// Game::MenuWindowUI: a row to go to, or the answer behind an open row.
bool Menu(uint32_t menu, uint8_t act, int32_t value) {
    constexpr uint32_t kOpenRows = 0x118, kAnswers = 0x124, kRows = 0x178;
    const int32_t rows = std::min(Int(menu + kRows), static_cast<int32_t>(kAnswers - kOpenRows));
    if (act == kGo) return value >= 0 && value < rows;
    if (act != kOk) return true;
    for (int32_t row = 0; row < rows; ++row)
        if (Memory::Read8(menu + kOpenRows + static_cast<uint32_t>(row)) != 0 && Int(Item(menu + kAnswers, row)) == value) return true;
    return false;
}

// The square that the piece whose turn it is stands on, and the one it came from. -1 if there is none.
std::pair<int32_t, int32_t> Standing() {
    constexpr uint32_t kTile = 0x188, kNextTile = 0x19C, kNumber = 0x70;
    const uint32_t progress = Memory::Read32(kProgress);
    const uint32_t piece = Memory::Read32(progress + 0x288 + Memory::Read32(progress + 0x408) * 4);
    const uint32_t tile = Memory::Read32(piece + kTile), before = Memory::Read32(piece + kNextTile);
    const int32_t here = tile == 0 ? -1 : Int(tile + kNumber);
    if (here < 0 || here >= static_cast<int32_t>(FsGuest::kPlaceCount)) return {-1, -1};
    return {here, before == 0 ? here : Int(before + kNumber)};
}

// Game::GPProcWalk: the next square of a way, or the one before.
bool Walk(CpuContext* ctx, uint32_t walk, uint8_t act, int32_t value) {
    constexpr uint32_t kMode = 0x38, kEntered = 0x70, kMoved = 0x41C, kLastMove = 0x22818;    // in Game::GameProgress
    const uint32_t progress = Memory::Read32(kProgress);
    if (act != kOk || value < 0 || Int(progress + kMode) != 8 || Int(walk + 0x28) != 0) return true;
    // While the piece moves, this can be the step after, and the game takes that one when the piece has arrived.
    int32_t moving = Int(walk + 0x84);
    if (Int(progress + kEntered) != 0) {
        const int32_t last = Int(progress + kLastMove);
        if (last >= 2 && last <= 4) moving = last == 2 ? 2 : 1;
        if (Int(walk + 0xB8) != 0) moving = 2;
    }
    if (moving != 0 || Int(walk + 0x8C) != 0) return true;
    const auto [here, from] = Standing();
    if (here < 0) return false;
    if (value == from && value != here && Int(progress + kMoved) != 0) return true;
    const std::vector<int32_t> ways = Ways(ctx);
    return std::find(ways.begin(), ways.end(), value) != ways.end();
}

// Game::GPProcViewMap: any square to look at, and one that fits the question to choose.
bool Map(CpuContext* ctx, uint32_t map, uint8_t act, int32_t value) {
    if (act != kSquare && act != kOk) return true;
    if (act == kOk && Int(map + 0x1C) == -1 && Memory::Read8(map + 0x43) == 0) return true;    // nothing to choose
    if (value < 0 || value >= Int(FsGuest::kPlaceNum)) return false;
    const FsGuest::Stack stack(ctx);
    const uint32_t tile = FsGuest::Call(ctx, 0x8007C598, {Memory::Read32(Memory::Read32(kProgress) + 0x284), static_cast<uint32_t>(value)});    // GetTile
    return tile != 0 && (act == kSquare || FsGuest::Call(ctx, 0x800E8D78, {map, tile, 0}) != 0);                                             // checkPlaceFlag
}

// Game::ChanceCardSelector: a card, and one that nobody has yet to choose.
bool Cards(uint32_t cards, uint8_t act, int32_t value) {
    constexpr uint32_t kOwners = FsGuest::kBoard + 0x51A4 + 0x80;    // eight to a row
    if (act != kGo && act != kOk) return true;
    const int32_t wide = Int(cards + 0x148), high = Int(cards + 0x14C);
    if (wide < 1 || wide > 8 || high < 1 || high > 8 || value < 0 || value >= wide * high) return false;
    return act == kGo || static_cast<int8_t>(Memory::Read8(kOwners + static_cast<uint32_t>(value / wide * 8 + value % wide))) < 0;
}

// Game::VacantListUI: what to build on a vacant plot. Going up and down is only a direction.
bool Build(uint32_t list, uint8_t act, int32_t value) {
    if (act != kLine) return true;
    return value >= 0 && value < 7 && (value != Int(list + 0x58) || Int(Item(list + 0x70, value)) == 1);
}

// Game::UIGameNumber: so many digits to the side, or a digit up or down.
bool Number(uint32_t number, uint8_t act, int32_t aside, int32_t up) {
    if (act != kGo) return true;
    const int32_t digits = Int(number + 0x5C);
    return aside >= -digits && aside <= digits && up >= -9 && up <= 9;
}
}  // namespace

std::vector<int32_t> Ways(CpuContext* ctx) {
    const auto [here, from] = Standing();
    if (here < 0) return {};
    const FsGuest::Stack stack(ctx, 0x20);
    const auto count = static_cast<int32_t>(FsGuest::Call(ctx, 0x8008FF50, {FsGuest::kPlaces + static_cast<uint32_t>(here) * FsGuest::kPlaceSize, stack.at(0), static_cast<uint32_t>(from), 0}));    // GetNextPlace
    std::vector<int32_t> ways;
    for (int32_t i = 0; i < std::min(count, 4); ++i) ways.push_back(Int(Item(stack.at(0), i)));    // the rest of the list isn't filled in
    return ways;
}

bool Allowed(CpuContext* ctx, uint32_t input) {
    const uint8_t act = Memory::Read8(input + kAct);
    if (act == kNothing) return true;
    const uint32_t owner = Memory::Read32(input + kOwner);
    const int32_t value = Int(input + kValue);
    switch (Memory::Read32(Memory::Read32(input) + 0x10)) {    // which procVirtualKey this screen has, as in fs_mouse.cpp
    case 0x801EBC6C: return Menu(owner, act, value);
    case 0x8018F280: return Walk(ctx, owner, act, value);
    case 0x800E88BC: return Map(ctx, owner, act, value);
    case 0x800D4D80: return Cards(owner, act, value);
    case 0x8015C55C: return Build(owner, act, value);
    case 0x80104C10: return Number(owner, act, value, Int(input + kSecond));
    case 0x8015E554:    // Game::MemberListUI: one of three players, where there is one
        return act != kGo || (value >= 0 && value < 3 && Int(Item(owner + 0x3C, value)) >= 0);
    case 0x80160090:    // Game::MemberPositionUI
        return (act != kGo && act != kOk) || (value >= 0 && value < std::min(Int(owner + 0x5C), 3));
    case 0x80111ADC:    // Game::AreaUI: a district
        return act != kGo || (value >= 0 && value < Int(owner + 0xAF4));
    case 0x8017EC70:    // Game::AreaSlotUI: the district where the player stopped it. Only that is ever sent, not the press.
        return act != kOk && (act != kDistrict || (value >= 0 && value < Int(FsGuest::kBoard + 0x5420)));
    case 0x800F3DFC:    // CShuffleBlockScene, Memory Block: past so many of its six blocks
        return act != kStep || std::abs(static_cast<int64_t>(value)) <= 6;
    case 0x80152370:    // Game::Race::System, Slurpodrome: to the next slime
        return act != kStep || value == 1 || value == -1;
    default: return true;
    }
}

bool InRange(uint32_t input) {
    constexpr int32_t kMostRows = 12;
    const uint8_t act = Memory::Read8(input + kAct);
    if (act == kNothing) return true;
    const uint32_t owner = Memory::Read32(input + kOwner);
    const int32_t value = Int(input + kValue), second = Int(input + kSecond);
    const auto below = [value](int32_t most) { return value >= 0 && value < most; };
    switch (Memory::Read32(Memory::Read32(input) + 0x10)) {
    case 0x801EBC6C: {
        const int32_t rows = std::clamp(Int(owner + 0x178), 0, kMostRows);
        if (act == kGo) return below(rows);
        if (act == kCancel || act == kLeave) return value == -1 || below(rows);    // the row to close with, or none
        if (act != kOk) return true;
        for (int32_t row = 0; row < rows; ++row)
            if (Int(Item(owner + 0x124, row)) == value) return true;
        return false;
    }
    case 0x800D4D80: return (act != kGo && act != kOk) || below(std::clamp(Int(owner + 0x148), 0, 8) * std::clamp(Int(owner + 0x14C), 0, 8));
    case 0x800E88BC: return act != kSquare || below(Int(FsGuest::kPlaceNum));
    case 0x8015C55C: return act != kLine || below(7);
    case 0x80104C10: return Number(owner, act, value, second);
    case 0x8015E554: return act != kGo || below(3);
    case 0x80160090: return (act != kGo && act != kOk) || below(3);
    case 0x80111ADC: return act != kGo || below(Int(owner + 0xAF4));
    case 0x8017EC70: return act != kDistrict || below(Int(FsGuest::kBoard + 0x5420));
    case 0x800F3DFC: return act != kStep || (value >= -6 && value <= 6);
    case 0x80152370: return act != kStep || value == 1 || value == -1;
    case 0x801DC1A0: case 0x801DEF54: return act != kGo || below(2);    // windows of two pages
    default: return true;
    }
}
}  // namespace OnlineMoves
