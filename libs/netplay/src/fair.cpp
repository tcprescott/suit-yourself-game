#include "netplay/fair.h"

#include <algorithm>
#include <cstring>
#include <random>

namespace netplay {
namespace {
constexpr std::array<uint32_t, 64> kRound = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

uint32_t turn(uint32_t value, int by) { return value >> by | value << (32 - by); }

void addBlock(std::array<uint32_t, 8>& state, const uint8_t* block) {
    std::array<uint32_t, 64> w;
    for (size_t i = 0; i < 16; ++i)
        w[i] = uint32_t{block[i * 4]} << 24 | uint32_t{block[i * 4 + 1]} << 16 | uint32_t{block[i * 4 + 2]} << 8 | block[i * 4 + 3];
    for (size_t i = 16; i < 64; ++i)
        w[i] = w[i - 16] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10);
    auto s = state;
    for (size_t i = 0; i < 64; ++i) {
        const uint32_t one = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + kRound[i] + w[i];
        const uint32_t two = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        s = {one + two, s[0], s[1], s[2], s[3] + one, s[4], s[5], s[6]};
    }
    for (size_t i = 0; i < 8; ++i) state[i] += s[i];
}
}  // namespace

Hash sha256(const uint8_t* data, size_t size) {
    std::array<uint32_t, 8> state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    size_t at = 0;
    for (; at + 64 <= size; at += 64) addBlock(state, data + at);
    std::array<uint8_t, 128> end{};
    const size_t rest = size - at, blocks = rest < 56 ? 1 : 2;
    if (rest > 0) std::memcpy(end.data(), data + at, rest);
    end[rest] = 0x80;
    const uint64_t bits = uint64_t{size} * 8;
    for (size_t i = 0; i < 8; ++i) end[blocks * 64 - 1 - i] = static_cast<uint8_t>(bits >> (8 * i));
    for (size_t i = 0; i < blocks; ++i) addBlock(state, end.data() + i * 64);
    Hash out;
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<uint8_t>(state[i / 4] >> (24 - i % 4 * 8));
    return out;
}

void FairDraws::begin(uint8_t self, const std::vector<uint8_t>& players) {
    std::random_device device;    // The system's own, which is made for secrets.
    Hash secret;
    for (size_t i = 0; i < secret.size(); i += 4) {
        const uint32_t word = device();
        for (size_t j = 0; j < 4; ++j) secret[i + j] = static_cast<uint8_t>(word >> (8 * j));
    }
    begin(self, players, secret);
}

void FairDraws::begin(uint8_t self, const std::vector<uint8_t>& players, const Hash& secret) {
    players_ = {};
    results_.clear();
    self_ = self < players_.size() ? self : 0;
    chain_.assign(1, secret);
    chain_.reserve(kDraws + 1);
    for (uint32_t i = 0; i < kDraws; ++i) chain_.push_back(sha256(chain_.back().data(), chain_.back().size()));
    for (const uint8_t player : players)
        if (player < players_.size()) players_[player].here = true;
    players_[self_].anchored = true;
    players_[self_].anchor = chain_.back();
}

void FairDraws::watch(const std::vector<uint8_t>& players) {
    Standings standings;
    for (const uint8_t player : players)
        if (player < standings.size()) standings[player].here = true;
    watch(0, standings);
}

bool FairDraws::watch(uint32_t draw, const Standings& standings) {
    players_ = {};
    results_.clear();
    self_ = kEveryone;
    chain_.assign(1, Hash{});
    if (draw > kDraws) return false;
    for (size_t i = 0; i < standings.size(); ++i) {
        const Standing& from = standings[i];
        Player& player = players_[i];
        player.here = from.here;
        player.anchored = from.anchored;
        player.anchor = from.before;
        if (!from.anchored) {
            if (!from.parts.empty() || (from.here && draw > 0)) return false;
            continue;
        }
        if (!from.here && from.parts.empty()) continue;    // They left before this draw, so they have no part in it.
        if (from.parts.size() > kDraws - draw) return false;
        player.parts.assign(draw, from.before);            // Of the earlier ones only the last matters.
        for (const Hash& part : from.parts)
            if (!show(player, part)) return false;
    }
    return true;
}

FairDraws::Standings FairDraws::standings(uint32_t draw) const {
    Standings all;
    for (size_t i = 0; i < all.size(); ++i) {
        const Player& player = players_[i];
        Standing& to = all[i];
        to.here = player.here;
        to.anchored = player.anchored;
        const size_t from = std::min<size_t>(draw, player.parts.size());
        to.before = from == 0 ? player.anchor : player.parts[from - 1];
        to.parts.assign(player.parts.begin() + static_cast<std::ptrdiff_t>(from), player.parts.end());
    }
    return all;
}

bool FairDraws::show(Player& player, const Hash& part) {
    if (sha256(part.data(), part.size()) != (player.parts.empty() ? player.anchor : player.parts.back())) return false;
    player.parts.push_back(part);
    return true;
}

bool FairDraws::anchored(uint8_t player, const Hash& anchor) {
    if (player >= players_.size() || player == self_ || !players_[player].here || players_[player].anchored) return false;
    players_[player].anchored = true;
    players_[player].anchor = anchor;
    return true;
}

bool FairDraws::shown(uint8_t player, const Hash& part) {
    if (!knows(player) || player == self_) return false;
    const std::vector<Hash>& parts = players_[player].parts;
    // Nobody gets past a draw without this player's part of it, so nobody can be further than one draw ahead.
    const Player* const self = self_ < players_.size() && players_[self_].here ? &players_[self_] : nullptr;
    if (parts.size() >= (self ? std::min<size_t>(self->parts.size() + 1, kDraws) : kDraws)) return false;
    return show(players_[player], part);
}

void FairDraws::left(uint8_t player) {
    if (player < players_.size() && player != self_) players_[player].here = false;
}

void FairDraws::cut(uint8_t player, size_t parts) {
    if (player >= players_.size() || player == self_ || players_[player].parts.size() <= parts) return;
    players_[player].parts.resize(parts);
    results_.erase(results_.lower_bound(static_cast<uint32_t>(parts)), results_.end());
}

std::optional<Hash> FairDraws::show(uint32_t draw) {
    if (self_ >= players_.size()) return {};
    Player& self = players_[self_];
    if (!self.here || draw != self.parts.size() || chain_.size() < 2) return {};
    for (const Player& player : players_)
        if (player.here && !player.anchored) return {};
    chain_.pop_back();
    self.parts.push_back(chain_.back());
    return chain_.back();
}

std::vector<uint8_t> FairDraws::missing(uint32_t draw) const {
    std::vector<uint8_t> who;
    for (uint8_t i = 0; i < players_.size(); ++i)
        if (players_[i].here && players_[i].parts.size() <= draw) who.push_back(i);
    return who;
}

std::optional<Hash> FairDraws::result(uint32_t draw) {
    if (const auto known = results_.find(draw); known != results_.end()) return known->second;
    if (!missing(draw).empty()) return {};
    std::vector<uint8_t> all;
    for (int shift = 24; shift >= 0; shift -= 8) all.push_back(static_cast<uint8_t>(draw >> shift));
    for (uint8_t i = 0; i < players_.size(); ++i) {
        if (players_[i].parts.size() <= draw) continue;    // left before this one
        all.push_back(i);
        all.insert(all.end(), players_[i].parts[draw].begin(), players_[i].parts[draw].end());
    }
    return results_[draw] = sha256(all.data(), all.size());
}

}  // namespace netplay
