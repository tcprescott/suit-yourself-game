// What somebody who starts to watch gets from the host, to follow a match that is already going on: how the match was
// made, its state when the turn began, and what has been decided since. It holds nothing that the players' copies
// haven't been sent too. See recomp/docs/watching.md.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "netplay/fair.h"
#include "netplay/protocol.h"

namespace OnlineMatch {

// What a match is made from.
constexpr uint8_t kComputer = 255, kNobody = 254;
constexpr uint32_t kCharacters = 26, kColors = 16;
struct Match {
    uint32_t seed = 0;
    struct Seat {
        uint8_t owner = kNobody;    // a player of the room, or one of the above
        uint8_t character = 0, color = 0;
    };
    std::array<Seat, 4> seats;
};
// The game never finishes loading when two players are the same character.
bool OneEach(const Match& match, const Match::Seat& seat);
// Whether every number in it can be right. The match can come from anybody who opened a room.
bool Usable(const Match& match);

// The beginning of a turn, from where it can be played again.
struct TurnStart {
    uint32_t turn = 0, decisions = 0, draws = 0;
    std::array<uint32_t, 4> rules{};     // the random numbers
    int16_t arcade = 0;                  // which arcade game comes next
    bool auctionIsNew = true;            // the first auction of a match begins with an explanation
    netplay::Bytes secret;               // what the random numbers are made from: nothing, or a hash
    netplay::Bytes state;                // MatchState
};
void Put(netplay::Bytes& out, const TurnStart& start);
// Takes everything that is left. False when it can't be right; the state is checked when it is used.
bool Take(netplay::Reader& in, TurnStart& start);

constexpr std::size_t kMostSetup = 1u << 20;    // the text of a match setup

struct CatchUp {
    std::string setup;                   // libs/matchsetup
    Match match;                         // the seats in the order of play, as they were when the turn began
    std::array<std::string, 4> names;    // of who had each seat first; empty for a computer player
    uint8_t left = 0, conceded = 0;      // a bit for each player of the room who is gone, and for each seat
    uint8_t attempt = 0;
    uint32_t check = 0;                             // the number under which all compare how this turn began
    netplay::FairDraws::Standings draws; // from the turn's first draw on, or from the match's first
    std::vector<std::pair<uint8_t, netplay::Bytes>> since;    // by who sent it
    std::optional<TurnStart> start;      // none before the first turn
};
constexpr std::size_t kMostCatchUp = 4u << 20;
netplay::Bytes Write(const CatchUp& from);
std::optional<CatchUp> ReadCatchUp(const netplay::Bytes& in);

} // namespace OnlineMatch
