// Random numbers for a match without a referee, which no player can choose or predict.
//
// Before the match each player makes up a secret and hashes it over and over. The last hash is their anchor, which all
// players get. For each draw everyone shows the hash before the one they showed last. The others check it by hashing it
// once, so it can't be made up on the spot, and nobody knows what comes until everyone has shown theirs. The number is
// made from all of them.
//
// The draws are counted, and the n-th part of each player belongs to the n-th draw, whatever they say. Otherwise a player
// who has seen the others' parts could throw away their own until one gives a number that they like.
//
// What it can't stop: a player who sees everybody else's part first and then leaves instead of showing their own.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "netplay/protocol.h"

namespace netplay {

using Hash = std::array<uint8_t, 32>;
Hash sha256(const uint8_t* data, size_t size);

class FairDraws {
public:
    // How many draws a secret is good for. A match of 100 turns needs about 1,500.
    static constexpr uint32_t kDraws = 16'384;

    // For the players with these ids, of whom one is on this machine.
    void begin(uint8_t self, const std::vector<uint8_t>& players);
    void begin(uint8_t self, const std::vector<uint8_t>& players, const Hash& secret);
    // To send to everybody at the start.
    const Hash& anchor() const { return chain_.back(); }

    // For somebody who only watches: no secret, and nothing of their own in any draw. From the start, or from a later draw
    // on, with what a player's standings() gave for that one.
    struct Standing {
        bool here = false, anchored = false;
        Hash before{};              // what the next part has to hash to
        std::vector<Hash> parts;    // that they have shown, from that draw on
    };
    using Standings = std::array<Standing, kMaxPlayers>;
    void watch(const std::vector<uint8_t>& players);
    bool watch(uint32_t draw, const Standings& standings);    // False when it can't be right.
    // Only what everybody has been shown.
    Standings standings(uint32_t draw) const;

    // From another player. False when it can't be right.
    bool anchored(uint8_t player, const Hash& anchor);
    bool shown(uint8_t player, const Hash& part);
    void left(uint8_t player);
    // For one who is gone: as if they had shown only this many parts. The numbers of the draws after them change with that.
    void cut(uint8_t player, size_t parts);
    size_t shownBy(uint8_t player) const { return player < players_.size() ? players_[player].parts.size() : 0; }
    // Whether this player takes part and their anchor has come, so that a wrong part is no accident.
    bool knows(uint8_t player) const { return player < players_.size() && players_[player].here && players_[player].anchored; }

    // This player's part of a draw, to send to everybody: once, and only after everyone's anchor has come. Ask for it
    // no sooner than the draw is due. The draws are 0, 1, 2 and so on.
    std::optional<Hash> show(uint32_t draw);
    // When everybody who is still there has shown their part. It stays the same if it is asked for again.
    std::optional<Hash> result(uint32_t draw);
    // Who has not shown theirs, of those who are still there.
    std::vector<uint8_t> missing(uint32_t draw) const;

private:
    struct Player {
        bool here = false, anchored = false;
        Hash anchor{};
        std::vector<Hash> parts;            // that they have shown, by draw
    };
    static bool show(Player& player, const Hash& part);
    std::array<Player, kMaxPlayers> players_;
    uint8_t self_ = 0;                      // or kEveryone for somebody who watches
    std::vector<Hash> chain_ = {Hash{}};    // the secret first; used from the end
    std::map<uint32_t, Hash> results_;
};

}  // namespace netplay
