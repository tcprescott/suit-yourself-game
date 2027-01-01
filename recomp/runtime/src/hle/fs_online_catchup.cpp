#include "fs_online_catchup.h"
#include "fs_online_room.h"

#include <algorithm>

#include "fs_match_state.h"

namespace OnlineMatch {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace catchup {
using netplay::Bytes;
using netplay::Hash;
using netplay::Reader;

constexpr uint32_t kMostTurns = 100'000;
constexpr std::size_t kMostSince = 20'000, kMostMessage = 64;

void Put8(Bytes& out, uint32_t value) { out.push_back(static_cast<uint8_t>(value)); }
void Put16(Bytes& out, uint32_t value) { Put8(out, value >> 8), Put8(out, value); }
void Put32(Bytes& out, uint32_t value) { Put16(out, value >> 16), Put16(out, value); }
template <class T> void PutAll(Bytes& out, const T& bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); }

Bytes Raw(Reader& in, std::size_t size) {
    Bytes out(size);
    in.raw(out.data(), size);
    return out;
}
} // namespace catchup

bool OneEach(const Match& match, const Match::Seat& seat) {
    if (seat.character >= kCharacters) return false;
    return std::none_of(match.seats.begin(), match.seats.end(), [&](const Match::Seat& other) {
        return &other != &seat && other.owner != kNobody && other.character == seat.character;
    });
}

bool Usable(const Match& match) {
    return std::all_of(match.seats.begin(), match.seats.end(), [&](const Match::Seat& seat) {
        return (seat.owner >= kNobody || seat.owner < netplay::kMaxPlayers) && seat.color < kColors && (seat.owner == kNobody || OneEach(match, seat));
    });
}

void Put(netplay::Bytes& out, const TurnStart& start) {
    catchup::Put32(out, start.turn);
    catchup::Put32(out, start.decisions);
    catchup::Put32(out, start.draws);
    for (const uint32_t word : start.rules) catchup::Put32(out, word);
    catchup::Put16(out, static_cast<uint16_t>(start.arcade));
    catchup::Put8(out, start.auctionIsNew);
    catchup::Put8(out, static_cast<uint32_t>(start.secret.size()));
    catchup::PutAll(out, start.secret);
    catchup::PutAll(out, start.state);
}

bool Take(netplay::Reader& in, TurnStart& start) {
    start.turn = in.u32();
    start.decisions = in.u32();
    start.draws = in.u32();
    for (uint32_t& word : start.rules) word = in.u32();
    start.arcade = static_cast<int16_t>(in.u16());
    start.auctionIsNew = in.u8() != 0;
    const std::size_t secret = in.u8();
    if (!in.ok() || start.turn > catchup::kMostTurns || start.draws > netplay::FairDraws::kDraws || start.arcade < -1 || start.arcade > 3 ||
        start.rules == decltype(start.rules){} || (secret != 0 && secret != std::tuple_size_v<netplay::Hash>)) return false;
    start.secret = catchup::Raw(in, secret);
    start.state = in.rest();
    return in.ok() && !start.state.empty() && start.state.size() <= MatchState::kMostBytes;
}

netplay::Bytes Write(const CatchUp& from) {
    netplay::Bytes out;
    catchup::Put32(out, static_cast<uint32_t>(from.setup.size()));
    catchup::PutAll(out, from.setup);
    catchup::Put32(out, from.match.seed);
    for (std::size_t i = 0; i < from.names.size(); ++i) {
        const Match::Seat& seat = from.match.seats[i];
        out.insert(out.end(), {seat.owner, seat.character, seat.color});
        catchup::Put8(out, static_cast<uint32_t>(std::min(from.names[i].size(), netplay::kMaxName)));
        out.insert(out.end(), from.names[i].begin(), from.names[i].begin() + static_cast<std::ptrdiff_t>(std::min(from.names[i].size(), netplay::kMaxName)));
    }
    out.insert(out.end(), {from.left, from.conceded, from.attempt});
    catchup::Put32(out, from.check);
    for (const auto& player : from.draws) {
        catchup::Put8(out, static_cast<uint32_t>(player.here | player.anchored << 1));
        catchup::PutAll(out, player.before);
        catchup::Put16(out, static_cast<uint32_t>(player.parts.size()));
        for (const netplay::Hash& part : player.parts) catchup::PutAll(out, part);
    }
    catchup::Put16(out, static_cast<uint32_t>(from.since.size()));
    for (const auto& [who, message] : from.since) {
        out.insert(out.end(), {who, static_cast<uint8_t>(message.size())});
        catchup::PutAll(out, message);
    }
    if (from.start) Put(out, *from.start);
    return out;
}

std::optional<CatchUp> ReadCatchUp(const netplay::Bytes& data) {
    netplay::Reader in(data.data(), data.size());
    CatchUp out;
    const std::size_t setup = in.u32();
    if (setup > kMostSetup || setup > data.size()) return {};
    const netplay::Bytes text = catchup::Raw(in, setup);
    out.setup.assign(text.begin(), text.end());
    out.match.seed = in.u32();
    for (std::size_t i = 0; i < out.names.size(); ++i) {
        Match::Seat& seat = out.match.seats[i];
        seat.owner = in.u8();
        seat.character = in.u8();
        seat.color = in.u8();
        out.names[i] = in.str();
        if (!out.names[i].empty() && !netplay::isValidName(out.names[i])) return {};
        out.names[i] = OnlineRoom::Harmless(std::move(out.names[i]));
    }
    out.left = in.u8();
    out.conceded = in.u8();
    out.attempt = in.u8();
    out.check = in.u32();
    if (out.check > catchup::kMostTurns) return {};
    for (auto& player : out.draws) {
        const uint8_t flags = in.u8();
        player.here = (flags & 1) != 0;
        player.anchored = (flags & 2) != 0;
        in.raw(player.before.data(), player.before.size());
        const std::size_t parts = in.u16();
        if (!in.ok() || parts > data.size() / player.before.size()) return {};
        player.parts.resize(parts);
        for (netplay::Hash& part : player.parts) in.raw(part.data(), part.size());
    }
    const std::size_t since = in.u16();
    if (!in.ok() || since > catchup::kMostSince) return {};
    for (std::size_t i = 0; i < since; ++i) {
        const uint8_t who = in.u8();
        const std::size_t size = in.u8();
        if (!in.ok() || who >= netplay::kMaxPlayers || size > catchup::kMostMessage) return {};
        out.since.emplace_back(who, catchup::Raw(in, size));
    }
    if (!in.ok() || !Usable(out.match)) return {};
    if (in.done()) return out;
    out.start.emplace();
    if (!Take(in, *out.start)) return {};
    return out;
}

} // namespace OnlineMatch
