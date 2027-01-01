// What the match log keeps of an online match besides the decisions, so that it can be played again: what all players
// drew together, and the bids that counted. See recomp/docs/match-log.md.
//
// Nobody may find in their log what is still hidden in the match. So nothing here is written before it has happened, and
// the players' parts of a draw and what is made of them directly (OnlineMatch's g_secret) are never written at all.
//
// This file knows nothing of the game, so that it can be tested without it: recomp/tests/unit/replay_log.cpp.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace SharedLog {

using Hash = std::array<uint8_t, 32>;    // the same as netplay::Hash
using RandomState = std::array<uint32_t, 4>;
constexpr int kAfterDecision = -1;
constexpr int kAuctionOver = -1;    // in place of a bidder

// Writes the lines, each without its braces and its frame.
class Recorder {
public:
    explicit Recorder(std::function<void(const std::string&)> line) : line_(std::move(line)) {}
    void clear();
    // The random numbers that the rules go on with after this many decisions: because of the last of them, or because a
    // draw was made for this mode. They are written once others have taken their place.
    void random(uint32_t decisions, int mode, const RandomState& state);
    void turn(uint32_t decisions);
    // The turn that began after this many decisions is played again.
    void back(uint32_t decisions);
    void card(uint32_t card);
    void bid(int bidder, uint32_t price);
    // How an arcade game is laid out, and what was drawn after the choice in it. Written when it is over.
    void arcadeOpens(const Hash& layout);
    void arcadeChoice(const Hash& drawn);
    void arcadeEnds();
    // The match is over, so nothing is hidden any more.
    void end();

private:
    struct Random {
        uint32_t decisions;
        int mode;
        RandomState state;
    };
    struct Arcade {
        Hash layout;
        std::optional<Hash> choice;
    };
    std::function<void(const std::string&)> line_;
    std::optional<Random> held_;
    std::optional<Arcade> arcade_;
};

// The same, read again.
struct Recorded {
    struct Arcade {
        Hash layout{};
        std::optional<Hash> choice;
    };
    struct Bid {
        uint32_t frame = 0;
        int bidder = kAuctionOver;
        uint32_t price = 0;
    };
    std::map<std::pair<uint32_t, int>, RandomState> random;    // by decisions and mode
    std::vector<uint8_t> cards;
    std::vector<Arcade> arcades;
    std::vector<Bid> bids;

    // Adds what a line of the log has. Anything else, and what can't be right, is left out.
    void add(const std::string& line);

    struct Size {
        std::size_t cards, arcades, bids;
    };
    Size size() const { return {cards.size(), arcades.size(), bids.size()}; }
    // Forgets what came after a turn that began after this many decisions.
    void cut(const Size& then, uint32_t decisions);
};

// The number of decisions in a line that Recorder::turn or back wrote.
std::optional<uint32_t> TurnIn(const std::string& line);
std::optional<uint32_t> BackIn(const std::string& line);

} // namespace SharedLog
