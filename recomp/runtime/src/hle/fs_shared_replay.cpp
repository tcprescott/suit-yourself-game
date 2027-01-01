// The rules had random numbers of their own in the online match, set again at each decision and each draw, so they get
// the same here, at the same moments: compare fs_online_match.cpp.
#include "fs_shared_replay.h"

#include <algorithm>
#include <random>
#include <utility>

#include "fs_online_match.h"
#include "fs_seats.h"
#include "memory.h"
#include "runtime_log.h"

namespace SharedReplay {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace playback {
using SharedLog::RandomState;
constexpr uint32_t kRandomState = 0x80814D68u, kProgressMode = 0x38u;
constexpr uint32_t kSeats = 0x218u, kSeatSize = 0x84u, kVolatileFlags = 0x8081727Cu, kSeatUsed = 0, kSeatElsewhere = 0x5C;    // in the match settings
constexpr int kModeTurnBegins = 3;
constexpr uint32_t kLongestPause = 90;    // frames before the next bid

SharedLog::Recorded g_recorded;
bool g_on = false, g_playing = false, g_inStep = false;
RandomState g_rules{}, g_pictures{};
uint32_t g_decisions = 0, g_turns = 0;
int g_mode = -1;
const RandomState* g_drawn = nullptr;    // for the next step
std::size_t g_cards = 0, g_arcades = 0, g_bids = 0;
uint32_t g_auctions = 0, g_sinceBid = 0, g_auctionEnded = 0;
bool g_overSent = false;                 // the end of this auction has been handed over

RandomState Read() {
    RandomState state;
    for (uint32_t i = 0; i < 4; ++i) state[i] = Memory::Read32(kRandomState + i * 4);
    return state;
}
void Write(const RandomState& state) {
    for (uint32_t i = 0; i < 4; ++i) Memory::Write32(kRandomState + i * 4, state[i]);
}
const RandomState* Find(int mode) {
    const auto found = g_recorded.random.find({g_decisions, mode});
    return found == g_recorded.random.end() ? nullptr : &found->second;
}
void Follow(const RandomState* next) {
    if (next == nullptr) return;
    if (g_inStep) Write(*next);
    else g_rules = *next;
}

// Hands over the next bid of this auction when it is due.
bool Bid() {
    if (g_mode != OnlineAuction::kMode || g_overSent || g_bids >= g_recorded.bids.size()) return false;
    const auto& bid = g_recorded.bids[g_bids];
    const uint32_t pause = g_bids == 0 ? kLongestPause : std::min(bid.frame - g_recorded.bids[g_bids - 1].frame, kLongestPause);
    if (++g_sinceBid < pause) return false;
    g_sinceBid = 0;
    ++g_bids;
    g_overSent = bid.bidder == SharedLog::kAuctionOver;
    if (g_overSent) g_auctionEnded = bid.frame;
    OnlineAuction::Replay({false, 0, g_auctions}, bid.bidder, bid.price);
    return true;
}
} // namespace playback
using namespace playback;

void Clear() {
    if (std::exchange(g_on, false)) OnlineAuction::Clear();
    g_playing = g_inStep = false;
    g_drawn = nullptr;
    g_recorded = {};
}

void Start(SharedLog::Recorded recorded, const RandomState& seed) {
    Clear();
    g_recorded = std::move(recorded);
    g_rules = seed;
    g_decisions = g_turns = g_auctions = g_sinceBid = g_auctionEnded = 0;
    g_cards = g_arcades = g_bids = 0;
    g_overSent = false;
    g_mode = -1;
    g_on = g_playing = true;
    OnlineAuction::Clear();
}

void HandOver() {
    if (!std::exchange(g_playing, false)) return;
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    for (uint32_t i = 0; i < 4 && flags != 0; ++i) {
        const uint32_t seat = flags + kSeats + i * kSeatSize;
        if (Memory::Read32(seat + kSeatUsed) != 0 && Memory::Read32(seat + kSeatElsewhere) != 0) FsSeats::GiveAway(static_cast<int>(i));
    }
}

bool On() { return g_on; }

bool BeforeStep() {
    if (!g_playing) return false;
    Follow(std::exchange(g_drawn, nullptr));
    g_pictures = Read();
    Write(g_rules);
    g_inStep = true;
    return Bid();
}

void AfterStep(CpuContext* ctx, uint32_t progress) {
    if (!std::exchange(g_inStep, false)) return;    // also when the recording ended in this step
    g_rules = Read();
    Write(g_pictures);
    const int mode = static_cast<int>(Memory::Read32(progress + kProgressMode));
    if (mode == g_mode) return;
    g_mode = mode;
    if (mode != OnlineAuction::kMode) g_drawn = Find(mode);    // that one is for the end of the auction
    if (g_playing) OnlineMatch::ForTests(ctx, progress, mode, g_turns);    // with the same switches as the first time
    if (mode == kModeTurnBegins) ++g_turns;
}

void Taken(int mode) {
    if (!g_playing || OnlineMatch::IsLoose(mode)) return;
    ++g_decisions;
    Follow(Find(SharedLog::kAfterDecision));
}

void TurnBegins() {
    if (g_on) OnlineMatch::HideCards();
}

void DrawCard(uint32_t board, uint32_t place) {
    if (!g_on) return;
    const auto left = OnlineMatch::CardsLeft(board, place);
    if (left.empty()) return;
    uint8_t card = left[std::random_device{}() % left.size()];
    if (g_playing) {
        if (g_cards < g_recorded.cards.size()) card = g_recorded.cards[g_cards++];
        else RT_LOG(RT_TAG_RUNTIME) << "Replay: the log has no venture card for this one" << std::endl;
    }
    Memory::Write16(board + place * 2, card);
}

std::optional<SharedLog::Hash> ArcadeOpens() {
    if (!g_playing || g_arcades >= g_recorded.arcades.size()) return {};
    return g_recorded.arcades[g_arcades++].layout;
}
std::optional<SharedLog::Hash> ArcadeChoice() {
    if (!g_playing || g_arcades == 0) return {};
    return g_recorded.arcades[g_arcades - 1].choice;
}

std::optional<OnlineAuction::Now> Auction() {
    if (!g_playing || !g_inStep || g_mode != OnlineAuction::kMode) return {};
    return OnlineAuction::Now{false, 0, g_auctions};
}
void AuctionOver() {
    Follow(Find(OnlineAuction::kMode));
    ++g_auctions;
    g_overSent = false;
}
uint32_t AuctionEnded() { return g_playing ? g_auctionEnded : 0; }
std::optional<uint32_t> AuctionWillEnd() {
    if (!g_playing) return {};
    const auto over = std::find_if(g_recorded.bids.begin() + static_cast<std::ptrdiff_t>(g_bids), g_recorded.bids.end(),
                                   [](const auto& bid) { return bid.bidder == SharedLog::kAuctionOver; });
    return over == g_recorded.bids.end() ? std::nullopt : std::optional(over->frame);
}

} // namespace SharedReplay
