#include "fs_online_auction.h"

#include <deque>
#include <optional>
#include <string>

#include "fs_guest.h"
#include "fs_online_match.h"
#include "fs_shared_replay.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_log.h"

namespace OnlineAuction {
namespace {
// What the host sends: u8 attempt, u32 how many decisions came before the auction, u8 which bidder of the three or kOver,
// u32 the price from now on.
constexpr uint8_t kOver = 0xFF;
constexpr uint32_t kProgressAuction = 0x240, kExplains = 0xE4;    // Game::GPProcAuction
constexpr uint32_t kBidders = 3, kMostPrice = 99999999;
constexpr std::size_t kSize = 10, kMostWaiting = 2000;
struct Bid {
    uint8_t attempt;
    uint32_t decisions;
    uint8_t bidder;
    uint32_t price;
};
std::deque<Bid> g_bids;

bool Older(uint8_t attempt, uint8_t than) { return static_cast<int8_t>(attempt - than) < 0; }

void Send(const Now& now, uint8_t bidder, uint32_t price) {
    RT_LOG(RT_TAG_RUNTIME) << "Online: " << (bidder == kOver ? "the auction is over" : "a bid of " + std::to_string(price) + " by bidder " + std::to_string(bidder)) << std::endl;
    OnlineMatch::SendAuction({now.attempt, static_cast<uint8_t>(now.decisions >> 24), static_cast<uint8_t>(now.decisions >> 16), static_cast<uint8_t>(now.decisions >> 8),
                              static_cast<uint8_t>(now.decisions), bidder, static_cast<uint8_t>(price >> 24), static_cast<uint8_t>(price >> 16),
                              static_cast<uint8_t>(price >> 8), static_cast<uint8_t>(price)});
}

// The next one for this auction. Those from an earlier one, or from a turn that began again, are gone.
const Bid* Next(const Now& now) {
    while (!g_bids.empty() && (Older(g_bids.front().attempt, now.attempt) || (g_bids.front().attempt == now.attempt && g_bids.front().decisions < now.decisions)))
        g_bids.pop_front();
    return !g_bids.empty() && g_bids.front().attempt == now.attempt && g_bids.front().decisions == now.decisions ? &g_bids.front() : nullptr;
}

// Game::GPProcAuction asks these two in every frame while they bid. In a match without others they only say what this
// computer thinks. The first gives the bid that counts, as bidder and price, or bidder -1; the second, whether it is over.
constexpr uint32_t kBidData = 0x27, kOverSignal = 0x17;

bool TakesBid(CpuContext* ctx, const Now& now) {
    if (now.decides && Next(now) == nullptr) return false;
    const uint32_t out = ctx->gpr[4];
    const Bid* const bid = Next(now);
    const bool some = bid != nullptr && bid->bidder != kOver;
    Memory::Write32(out, some ? bid->bidder : 0xFFFFFFFFu);
    Memory::Write32(out + 4, some ? bid->price : 0);
    if (some || (bid != nullptr && now.decides)) g_bids.pop_front();
    ctx->gpr[3] = 1;
    return true;
}
}  // namespace

bool Arrived(const uint8_t* data, std::size_t size, uint8_t attempt) {
    if (size != kSize || g_bids.size() >= kMostWaiting) return false;
    const auto number = [data](std::size_t at) { return static_cast<uint32_t>(data[at]) << 24 | static_cast<uint32_t>(data[at + 1]) << 16 | static_cast<uint32_t>(data[at + 2]) << 8 | data[at + 3]; };
    const Bid bid{data[0], number(1), data[5], number(6)};
    if ((bid.bidder >= kBidders && bid.bidder != kOver) || bid.price > kMostPrice) return false;
    if (!Older(bid.attempt, attempt)) g_bids.push_back(bid);
    return true;
}

void Clear() { g_bids.clear(); }

void Replay(const Now& now, int bidder, uint32_t price) {
    g_bids.push_back({now.attempt, now.decisions, bidder < 0 ? kOver : static_cast<uint8_t>(bidder), price});
}

uint32_t Explains() { return Memory::Read32(Memory::Read32(0x80817708u) + kProgressAuction) + kExplains; }    // Game::GameProgress
bool IsNew() { return Memory::Read8(Explains()) != 0; }
void SetNew(bool isNew) { Memory::Write8(Explains(), isNew); }

void Hold(CpuContext* ctx, uint32_t progress) {
    constexpr uint32_t kOwner = 0x20;
    for (uint32_t i = 0; i < Memory::Read32(FsGuest::kPlaceNum); ++i) {
        const uint32_t place = FsGuest::kPlaces + i * FsGuest::kPlaceSize;
        if (!FsGuest::IsShop(Memory::Read8(place + FsGuest::kPlaceType)) || static_cast<int32_t>(Memory::Read32(place + kOwner)) >= 0) continue;
        const FsGuest::Stack stack(ctx);
        FsGuest::Call(ctx, 0x801312F4u, {Memory::Read32(progress + kProgressAuction), i});    // GPProcAuction::AddAdjustShop
        return;
    }
}
}  // namespace OnlineAuction

namespace OnlineAuction {
namespace {
// In an online match, or in the replay of one.
std::optional<Now> AuctionNow() {
    const auto now = OnlineMatch::Auction();
    return now ? now : SharedReplay::Auction();
}
}  // namespace
}  // namespace OnlineAuction

// Game::GameInputSignal::SyncData(what, out, size, fill)
extern "C" void FS_AuctionBid(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80097440u);
    const auto now = ctx->gpr[3] == OnlineAuction::kBidData ? OnlineAuction::AuctionNow() : std::nullopt;
    const uint32_t out = ctx->gpr[4];
    const bool taken = now && OnlineAuction::TakesBid(ctx, *now);
    if (!taken) (*next)(ctx);
    if (!now || ctx->gpr[3] == 0 || Memory::Read32(out) >= OnlineAuction::kBidders) return;
    if (!taken) OnlineAuction::Send(*now, static_cast<uint8_t>(Memory::Read32(out)), Memory::Read32(out + 4));
    OnlineMatch::BidCounts(static_cast<int>(Memory::Read32(out)), Memory::Read32(out + 4));
}
REGISTER_NATIVE_WRAPPER_AS(0xF0097440, FS_AuctionBid, "FS_AuctionBid");

// Network::WiFiMatching::SyncSignal(what, whether it is so here)
extern "C" void FS_AuctionOver(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8014CC28u);
    const auto now = ctx->gpr[3] == OnlineAuction::kOverSignal ? OnlineAuction::AuctionNow() : std::nullopt;
    if (!now) return (*next)(ctx);
    bool over = ctx->gpr[4] != 0;
    if (now->decides) {
        if (over) OnlineAuction::Send(*now, OnlineAuction::kOver, 0);
    } else {
        const auto* const bid = OnlineAuction::Next(*now);
        over = bid != nullptr && bid->bidder == OnlineAuction::kOver;
    }
    if (over && !now->decides) OnlineAuction::g_bids.pop_front();
    if (over) OnlineMatch::Playing() ? OnlineMatch::AuctionOver() : SharedReplay::AuctionOver();
    ctx->gpr[3] = over ? 1 : 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF014CC28, FS_AuctionOver, "FS_AuctionOver");
