// Auctions in an online match. Everybody bids whenever they like and the clock runs by itself, so the host decides which
// bid comes next and when it is over, as one of the consoles did in the original's online mode.
#pragma once

#include <cstddef>
#include <cstdint>

#include "abi_bridge.h"

namespace OnlineAuction {
constexpr int kMode = 112;    // while they bid; the presses there change nothing else

// Which auction this is, from OnlineMatch.
struct Now {
    bool decides;          // here, and not on the host's computer
    uint8_t attempt;
    uint32_t decisions;    // before it
};
// From the host. False when it makes no sense.
bool Arrived(const uint8_t* data, std::size_t size, uint8_t attempt);
void Clear();
// From a match log, for an auction in which this computer doesn't decide: a bidder of the three, or a negative number for its end.
void Replay(const Now& now, int bidder, uint32_t price);

// The first auction of a match begins with an explanation, which waits for decisions that the later ones don't have.
bool IsNew();
void SetNew(bool isNew);

// For tests: a shop that nobody has is auctioned at the end of this turn.
void Hold(CpuContext* ctx, uint32_t progress);
}  // namespace OnlineAuction
