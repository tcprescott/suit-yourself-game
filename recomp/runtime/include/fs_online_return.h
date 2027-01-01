// When this player's connection to a room ends: whether and when to try to get back into it. Used by OnlineRoom, which has
// the connection. See recomp/docs/coming-back.md.
#pragma once

#include <chrono>
#include <deque>
#include <optional>

#include "netplay/protocol.h"

namespace OnlineReturn {

using Clock = std::chrono::steady_clock;

class Way {
public:
    // The connection has ended, for this reason, or couldn't be made again. True if Due() will say when to try. Outside
    // of a match nobody waits long.
    bool Lost(netplay::ErrorCode error, bool canComeBack, bool isHost, bool inMatch, Clock::time_point now = Clock::now());
    bool Active() const { return m_began.has_value(); }
    bool Due(Clock::time_point now = Clock::now());
    void Returned(Clock::time_point now = Clock::now());
    void Stop() { m_began.reset(); }
    // Why there is no way back, after Lost was false.
    netplay::ErrorCode Reason() const { return m_reason; }

private:
    std::optional<Clock::time_point> m_began, m_hostAway, m_next;
    std::deque<Clock::time_point> m_returns;
    netplay::ErrorCode m_first = netplay::ErrorCode::None, m_reason = netplay::ErrorCode::None;
};

// Whether an error passes: the server can't be reached, or has only just started again.
bool Passes(netplay::ErrorCode error);

} // namespace OnlineReturn
