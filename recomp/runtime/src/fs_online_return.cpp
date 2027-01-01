#include "fs_online_return.h"

#include <random>

namespace OnlineReturn {
namespace detail {
using std::chrono::milliseconds;
using std::chrono::minutes;
using std::chrono::seconds;
using netplay::ErrorCode;

// As long as the server keeps a seat, and a little more, because it may have started again after the host came back.
constexpr auto kForHost = seconds(150), kInMatch = seconds(300), kOutside = seconds(60);
constexpr std::size_t kMostReturns = 10;    // in three minutes

// Not everybody at the same moment, after a server has restarted.
milliseconds Between(int least, int most) {
    static std::mt19937 dice{std::random_device{}()};
    return milliseconds(std::uniform_int_distribution(least, most)(dice));
}
} // namespace detail

bool Passes(netplay::ErrorCode error) {
    using netplay::ErrorCode;
    return error == ErrorCode::ConnectionLost || error == ErrorCode::TimedOut || error == ErrorCode::CannotConnect || error == ErrorCode::ServerFull ||
           error == ErrorCode::HostAway || error == ErrorCode::TooManyTries;
}

bool Way::Lost(netplay::ErrorCode error, bool canComeBack, bool isHost, bool inMatch, Clock::time_point now) {
    using netplay::ErrorCode;
    m_reason = error;
    const bool again = m_began.has_value();
    if (!again) {
        while (!m_returns.empty() && now - m_returns.front() > detail::minutes(3)) m_returns.pop_front();
        if (!canComeBack || !Passes(error) || m_returns.size() >= detail::kMostReturns) return false;
        m_began = now;
        m_first = error;
        m_hostAway.reset();
        m_next = now + detail::Between(500, 1500);
        return true;
    }
    if (error == ErrorCode::HostAway && !m_hostAway) m_hostAway = now;
    const bool tooLong = now - *m_began > (inMatch ? detail::kInMatch : detail::kOutside) || (m_hostAway && now - *m_hostAway > detail::kForHost);
    if (canComeBack && Passes(error) && !tooLong) {
        m_next = now + (error == ErrorCode::TooManyTries ? detail::Between(10000, 20000) : detail::Between(2000, 4000));
        return true;
    }
    Stop();
    if (tooLong) m_reason = m_hostAway ? ErrorCode::HostLeft : m_first;
    else if (error == ErrorCode::NoSuchRoom || !inMatch) m_reason = isHost || !inMatch ? m_first : ErrorCode::HostLeft;    // Only a match keeps a seat.
    return false;
}

bool Way::Due(Clock::time_point now) {
    if (!m_began || !m_next || now < *m_next) return false;
    m_next.reset();
    return true;
}

void Way::Returned(Clock::time_point now) {
    m_returns.push_back(now);
    Stop();
}

} // namespace OnlineReturn
