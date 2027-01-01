// The state of a match as bytes. See fs_match_state.h. The layout is that of Gm::Board::SaveGame 0x800837D0.
#include "fs_match_state.h"

#include <algorithm>
#include <cstring>

#include "custom_boards.h"
#include "fs_guest.h"
#include "fs_mod_memory.h"
#include "memory.h"

namespace MatchState {
namespace {
using FsGuest::Call;
using FsGuest::Stack;
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kMagic = 0xABCDEF01u;
constexpr size_t kSize = 4, kTime = 8, kTimeSize = 6, kMap = 0x10, kSwitch = 0x12, kEasy = 0x14, kRandom = 0x18,
                 kTarget = 0x2C, kLoop = 0x36, kCurrent = 0x38, kSquareCount = 0x3E, kDistrictCount = 0x40;
constexpr size_t kCards = 0x42, kCardOwners = 0xC2, kCardsEnd = 0x102;    // the venture cards, and who took each
constexpr size_t kPlayers = 0x124, kPlayer = 0x4B0, kPlayerCount = 7;    // and the three guests
constexpr size_t kGraph = 0x3C, kGraphSize = 0x400, kLevel = 0x440, kTurns = 0x442, kPosition = 0x446,
                 kCameFrom = 0x448, kStock = 0x44C, kSuits = 0x464, kSuitKinds = 5, kNext = 0x46E;
constexpr size_t kDistricts = 0x21F4, kDistrict = 8, kMostDistricts = 12;
constexpr size_t kSquares = 0x2254, kSquare = 0x28, kWays = 8, kWaysEnd = 0x18, kParameter = 0x18, kBase = 0x1A, kBaseSize = 4, kOwner = 0x20;
constexpr size_t kMostSquares = 128;
// In Gm::g_board
constexpr uint32_t kBoardMap = FsGuest::kBoard + 0x53F0u, kBoardDistricts = FsGuest::kBoard + 0x5420u,
                   kBoardLoop = FsGuest::kBoard + 0x5738u;

uint32_t Word(const Bytes& in, size_t at) {
    return uint32_t{in[at]} << 24 | uint32_t{in[at + 1]} << 16 | uint32_t{in[at + 2]} << 8 | in[at + 3];
}
int Half(const Bytes& in, size_t at) { return static_cast<int16_t>(in[at] << 8 | in[at + 1]); }
int Byte(const Bytes& in, size_t at) { return static_cast<int8_t>(in[at]); }
// A shop, or a vacant plot with or without something on it.
bool IsShop(int type) { return type == 0 || (type >= 0x30 && type <= 0x37); }
bool Within(int value, int low, int high) { return value >= low && value <= high; }

// Memory of the game's, for as long as this lives.
class Room {
public:
    Room(CpuContext* ctx, uint32_t size) : ctx_(ctx), at_(FsGuest::New(ctx, size)) {}
    ~Room() {
        if (at_ != 0) FsGuest::Delete(ctx_, at_);
    }
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;
    uint32_t at() const { return at_; }

private:
    CpuContext* ctx_;
    uint32_t at_;
};
} // namespace

std::vector<uint8_t> Take(CpuContext* ctx) {
    const Room room(ctx, kMostBytes + 4);
    if (room.at() == 0) return {};
    const Stack stack(ctx);
    const uint32_t size = Call(ctx, 0x800837D0u, {FsGuest::kBoard, room.at(), kMostBytes + 4});    // SaveGame
    if (size < kSquares + kSquare || size > kMostBytes) return {};
    const uint8_t* bytes = Memory::GetPointer(room.at(), size);
    Bytes state(bytes, bytes + size);
    // What the rules don't use, and restoring doesn't bring back: the time, and the value and price of what is no shop.
    std::fill_n(state.begin() + kTime, kTimeSize, uint8_t{0});
    for (size_t square = kSquares; square + kSquare <= state.size(); square += kSquare)
        if (!IsShop(Half(state, square))) std::fill_n(state.begin() + static_cast<std::ptrdiff_t>(square + kBase), kBaseSize, uint8_t{0});
    return state;
}

Random GetRandom(const std::vector<uint8_t>& state) {
    Random random{};
    if (state.size() >= kRandom + 16)
        for (size_t i = 0; i < random.size(); ++i) random[i] = Word(state, kRandom + i * 4);
    return random;
}

void SetRandom(std::vector<uint8_t>& state, const Random& random) {
    if (state.size() < kRandom + 16) return;
    for (size_t i = 0; i < 16; ++i) state[kRandom + i] = static_cast<uint8_t>(random[i / 4] >> (24 - i % 4 * 8));
}

std::string Problem(const std::vector<uint8_t>& state) {
    if (state.size() < kSquares + kSquare || state.size() > kMostBytes) return "it has the wrong size";
    if (Word(state, 0) != kMagic || Word(state, kSize) != state.size()) return "it is not a match";
    const int squares = Half(state, kSquareCount), districts = Half(state, kDistrictCount);
    if (squares < 1 || squares > static_cast<int>(kMostSquares) ||
        state.size() != kSquares + static_cast<size_t>(squares) * kSquare) return "it has the wrong size";
    if (squares != static_cast<int>(Memory::Read32(FsGuest::kPlaceNum)) ||
        districts != static_cast<int>(Memory::Read32(kBoardDistricts)) ||
        !Within(districts, 0, static_cast<int>(kMostDistricts)) ||
        Half(state, kLoop) != static_cast<int>(Memory::Read32(kBoardLoop))) return "it is from another board";
    if (Half(state, kEasy) != static_cast<int>(Memory::Read32(FsGuest::kEasyRule))) return "it is from other rules";
    const auto* custom = CustomBoards::Current();
    const int layouts = custom ? static_cast<int>(custom->layouts.size()) : 4;
    if (!Within(Half(state, kSwitch), 0, layouts - 1) || !Within(Half(state, kCurrent), 0, 3) || Word(state, kTarget) > 999999999u)
        return "its turn is damaged";
    for (size_t at = kCards; at < kCardsEnd; ++at)
        if (at >= kCardOwners ? !Within(Byte(state, at), -1, 3) : !Within(state[at], 0, 128) && state[at] != 0xFF)
            return "its venture cards are damaged";
    for (size_t i = 0; i < kPlayerCount; ++i) {
        const size_t player = kPlayers + i * kPlayer;
        if (!Within(Half(state, player + kPosition), 0, squares - 1) ||
            !Within(Half(state, player + kCameFrom), -1, squares - 1) || !Within(Half(state, player + kLevel), 0, 9999) ||
            !Within(Half(state, player + kTurns), 0, 9999) || !Within(Byte(state, player + kNext), -1, 3) ||
            !Within(Byte(state, player + kNext + 1), -1, 3)) return "a player is damaged";
        for (size_t kind = 0; kind < kSuitKinds; ++kind)
            if (Byte(state, player + kSuits + kind) < 0) return "a player's suits are damaged";
        for (size_t district = 0; district < kMostDistricts; ++district)
            if (Half(state, player + kStock + district * 2) < 0) return "a player's stock is damaged";
    }
    for (size_t i = 0; i < static_cast<size_t>(squares); ++i) {
        const size_t square = kSquares + i * kSquare;
        const int type = Half(state, square);
        if (!Within(type, 0, 0x37) || !Within(Half(state, square + kOwner), -1, 3)) return "a square is damaged";
        if (IsShop(type) && !Within(Byte(state, square + kParameter), -1, std::max(districts, 1) - 1))
            return "a shop's district is damaged";
        for (size_t way = kWays; way < kWaysEnd; ++way)
            if (state[square + way] >= squares && state[square + way] != 0xFF) return "a square's paths are damaged";
    }
    return {};
}

bool Restore(CpuContext* ctx, const std::vector<uint8_t>& state) {
    if (!Problem(state).empty()) return false;
    const auto size = static_cast<uint32_t>(state.size());
    const Room room(ctx, size);
    if (room.at() == 0) return false;
    std::memcpy(Memory::GetPointer(room.at(), size), state.data(), size);
    const uint32_t map = Memory::Read32(kBoardMap);
    const Stack stack(ctx);
    const auto answer = static_cast<int32_t>(Call(ctx, 0x80083CB8u, {FsGuest::kBoard, room.at()}));    // LoadGame
    Memory::Write32(kBoardMap, map);
    return answer > 0;
}

uint64_t Hash(std::vector<uint8_t> state) {
    if (state.size() < kSquares) return 0;
    const auto clear = [&](size_t at, size_t size) { std::fill_n(state.begin() + static_cast<std::ptrdiff_t>(at), size, uint8_t{0}); };
    clear(kMap, 2);
    clear(kRandom, 16);
    // The guests' graphs hold what mods keep for the match, if it has any.
    const size_t graphs = FsModMemory::HasNumbers(state) ? 4 : kPlayerCount;
    for (size_t i = 0; i < graphs; ++i) clear(kPlayers + i * kPlayer + kGraph, kGraphSize);
    uint64_t hash = 14695981039346656037u;    // FNV-1a
    for (const uint8_t byte : state) hash = (hash ^ byte) * 1099511628211u;
    return hash;
}
} // namespace MatchState
