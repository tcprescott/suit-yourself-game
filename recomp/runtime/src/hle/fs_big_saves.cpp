// Quick saves of matches on boards with 88 squares or more.
//
// The save file has 0x3000 bytes for a match, and Gm::Board::SaveGame writes 0x28 for each square after 0x2254 for the
// rest. With 88 squares it writes nothing, so what was there before stays, and going on with it is another match. Here
// the squares are packed until they fit. The rest stays where the game and others look for it, and the size in it is
// that of the packed match, which tells it from one that isn't: there the number of squares gives the size.
//
// That large boards can't be saved is known from FortuneStreetFixes (https://github.com/BoIitos/FortuneStreetFixes).
#include "fs_big_saves.h"

#include <algorithm>
#include <cstring>

#include "abi_bridge.h"
#include "community/pack.h"
#include "fs_guest.h"
#include "fs_match_state.h"
#include "memory.h"
#include "runtime_log.h"

namespace BigSaves {
namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kMagic = 0xABCDEF01u, kSize = 4, kSquareCount = 0x3E;
constexpr uint32_t kSquares = 0x2254, kSquare = 0x28, kMostSquares = 128;

uint32_t Word(const Bytes& in, size_t at) {
    return uint32_t{in[at]} << 24 | uint32_t{in[at + 1]} << 16 | uint32_t{in[at + 2]} << 8 | in[at + 3];
}
void SetWord(Bytes& out, size_t at, uint32_t value) {
    for (size_t i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(value >> (24 - i * 8));
}

// The same bytes of all squares one after another, which packs far better than one square after another.
Bytes Turned(const Bytes& in, size_t rows) {
    const size_t columns = in.size() / rows;
    Bytes out(in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i % columns * rows + i / columns] = in[i];
    return out;
}
} // namespace

bool Finish(CpuContext* ctx, uint32_t saved, uint32_t room) {
    const uint32_t squares = Memory::Read32(FsGuest::kPlaceNum), whole = kSquares + squares * kSquare;
    if (whole <= room) return true;    // the game wrote it
    Memory::Write32(saved, 0);
    if (squares > kMostSquares) return false;
    const uint32_t memory = FsGuest::New(ctx, whole);
    if (memory == 0) return false;
    uint32_t size;
    {
        const FsGuest::Stack stack(ctx);
        size = FsGuest::Call(ctx, 0x800837D0u, {FsGuest::kBoard, memory, whole});    // SaveGame
    }
    const uint8_t* bytes = Memory::GetPointer(memory, whole);
    Bytes match(bytes, bytes + whole);
    FsGuest::Delete(ctx, memory);
    if (size != whole) return false;
    const Bytes packed = community::pack(Turned({match.begin() + kSquares, match.end()}, squares));
    match.resize(kSquares);
    match.insert(match.end(), packed.begin(), packed.end());
    if (packed.empty() || match.size() > room) {
        RT_LOG(RT_TAG_RUNTIME) << "Quick save: the board's " << squares << " squares take " << packed.size() << " bytes, which is too much" << std::endl;
        return false;
    }
    SetWord(match, kSize, static_cast<uint32_t>(match.size()));
    match.resize(room);
    std::memcpy(Memory::GetPointer(saved, room), match.data(), room);
    return true;
}

std::optional<Bytes> Unpack(const Bytes& saved) {
    if (saved.size() < kSquares || Word(saved, 0) != kMagic) return std::nullopt;
    const uint32_t size = Word(saved, kSize), squares = uint32_t{saved[kSquareCount]} << 8 | saved[kSquareCount + 1];
    if (size < kSquares || size > saved.size() || squares == 0 || squares > kMostSquares) return std::nullopt;
    const uint32_t whole = kSquares + squares * kSquare;
    Bytes match(saved.begin(), saved.begin() + size);
    if (size == whole) return match;
    const auto turned = community::unpack(saved.data() + kSquares, size - kSquares, squares * kSquare);
    if (!turned) return std::nullopt;
    const Bytes rest = Turned(*turned, kSquare);
    match.resize(kSquares);
    match.insert(match.end(), rest.begin(), rest.end());
    SetWord(match, kSize, whole);
    return match;
}

Readable::Readable(CpuContext* ctx, uint32_t saved) : ctx_(ctx), saved_(saved) {
    if (saved == 0 || Memory::Read32(saved) != kMagic) return;
    const uint32_t size = Memory::Read32(saved + kSize), squares = Memory::Read16(saved + kSquareCount);
    if (size == kSquares + squares * kSquare || size < kSquares || size > MatchState::kMostBytes) return;
    const uint8_t* bytes = Memory::GetPointer(saved, size);
    const auto match = Unpack({bytes, bytes + size});
    const uint32_t need = match ? static_cast<uint32_t>(match->size()) : 4;
    own_ = FsGuest::New(ctx, need);
    if (own_ == 0) return;
    if (match) std::memcpy(Memory::GetPointer(own_, need), match->data(), need);
    else Memory::Write32(own_, 0);    // LoadGame leaves the board alone, so a new match begins
}

Readable::~Readable() {
    if (own_ == 0) return;
    const uint32_t answer = ctx_->gpr[3];    // LoadGame's
    FsGuest::Delete(ctx_, own_);
    ctx_->gpr[3] = answer;
}

} // namespace BigSaves
