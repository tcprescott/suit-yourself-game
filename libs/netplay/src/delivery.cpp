#include "netplay/delivery.h"

#include <algorithm>

namespace netplay {
namespace {
using std::chrono::seconds;
constexpr auto kTellEvery = seconds(15), kAskEvery = seconds(5), kServeEvery = seconds(2);
constexpr size_t kMostKept = 4 * 1024 * 1024;  // From one player. Usually it is a few messages.
// Well under what a server lets one player send, because the host also sends the match so far to whoever watches.
constexpr double kBytes = 100'000, kMostBytes = 500'000, kCount = 60, kMostCount = 250;

void put32(Bytes& out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(value >> shift));
}
}  // namespace

void Delivery::Log::add(Bytes message) {
    bytes += message.size();
    messages.push_back(std::move(message));
    while (bytes > kMostKept && messages.size() > 1) drop(first + 1);
}
void Delivery::Log::drop(uint32_t before) {
    while (!messages.empty() && first < before) {
        bytes -= messages.front().size();
        messages.pop_front();
        ++first;
    }
}

void Delivery::begin(uint8_t self) {
    *this = {};
    self_ = self;
    bytes_ = kMostBytes;
    count_ = kMostCount;
}

void Delivery::joined(uint8_t player) {
    if (player >= others_.size() || player == self_) return;
    others_[player] = {};
    others_[player].here = true;
    tell_ = true;  // So that they know where our numbers are.
}

void Delivery::left(uint8_t player) {
    if (player < others_.size()) others_[player] = {};
}

void Delivery::matchStarts() {
    start_ = log_.end();
    for (Other& other : others_) {
        const uint32_t next = other.next == kUnknown ? 0 : other.next;
        other.log = {};
        other.log.first = next;
    }
}

void Delivery::gone(uint8_t player) {
    if (self_ != kHostId || player >= others_.size() || player == self_ || !others_[player].here || others_[player].isGone) return;
    Other& other = others_[player];
    other.isGone = true;
    other.end = other.next == kUnknown ? 0 : other.next;
    Bytes message{kGone, player};
    put32(message, std::min(other.log.first, other.end));
    put32(message, other.end);
    settle(player);
    send(std::move(message));
}

void Delivery::cameBack() {
    ask_ = true;
    for (Other& other : others_) other.served = {};
}

void Delivery::send(Bytes message) {
    if (self_ == kEveryone) return;
    log_.add(std::move(message));
}

bool Delivery::next(Arrived& out) {
    if (arrived_.empty()) return false;
    out = std::move(arrived_.front());
    arrived_.pop_front();
    return true;
}

// Everything from a player who is gone has arrived.
void Delivery::settle(uint8_t player) {
    Other& other = others_[player];
    if (!other.isGone || other.ended) return;
    if (other.next != kUnknown && other.next < other.end) {
        other.gap = true;
        return;
    }
    other.ended = true;
    other.gap = false;
    Arrived last;
    last.from = player;
    last.gone = true;
    last.number = other.end;
    last.extra = other.next != kUnknown && other.next > other.end;
    arrived_.push_back(std::move(last));
}

bool Delivery::accept(uint8_t from, uint32_t number, Bytes message) {
    Other& other = others_[from];
    if (other.ended || (other.isGone && number >= other.end)) return true;
    if (other.next == kUnknown) other.next = other.since = other.log.first = number;
    if (number > other.next) other.gap = true;  // It comes again, with those before it.
    if (number != other.next) return true;
    ++other.next;
    if (self_ == kHostId) other.log.add(message);
    if (message.empty()) return true;
    if (message[0] == kGone) {
        Reader in(message.data() + 1, message.size() - 1);
        const uint8_t player = in.u8();
        const uint32_t first = in.u32(), end = in.u32();
        if (from != kHostId || !in.done() || player == kHostId || player >= others_.size() || first > end) return false;
        Other& who = others_[player];
        if (player == self_ || who.isGone) return true;
        who.isGone = true;
        who.end = end;
        if (who.next == kUnknown) who.next = first;
        settle(player);
        return true;
    }
    Arrived one;
    one.from = from;
    one.message = std::move(message);
    one.number = number;
    arrived_.push_back(std::move(one));
    return true;
}

bool Delivery::receive(uint8_t from, const Bytes& data, Clock::time_point now) {
    if (from >= others_.size() || from == self_ || !owns(data)) return false;
    Other& other = others_[from];
    if (!other.here) other.here = true;
    Reader in(data.data() + 1, data.size() - 1);
    if (data[0] == kNumbered) {
        const uint32_t number = in.u32();
        Bytes message = in.rest();
        return in.ok() && number < kUnknown - 1 && accept(from, number, std::move(message));
    }
    if (data[0] == kFor) {
        const uint8_t whose = in.u8();
        const uint32_t number = in.u32();
        Bytes message = in.rest();
        if (!in.ok() || from != kHostId || whose == kHostId || whose >= others_.size() || (!message.empty() && message[0] == kGone)) return false;
        // Only after it has said that they are gone, or it could speak for a player who is there.
        if (whose == self_ || !others_[whose].isGone) return true;
        if (!accept(whose, number, std::move(message))) return false;
        settle(whose);
        return true;
    }
    const bool wants = in.u8() != 0;
    const uint32_t theirNext = in.u32();
    Numbers have;
    for (uint32_t& number : have) number = in.u32();
    if (!in.done() || theirNext == kUnknown) return false;
    other.have = have;
    if (other.next == kUnknown && !other.isGone) other.next = other.since = other.log.first = theirNext;
    if (!other.isGone && theirNext > other.next) other.gap = true;  // Lost, with nothing after it that would show it.
    if (self_ == kEveryone) return true;
    trim();
    if (!wants || now - other.served < kServeEvery) return true;
    other.served = now;
    const uint32_t mine = have[self_] == kUnknown ? start_ : have[self_];
    cursor_ = std::min(cursor_, std::clamp(mine, log_.first, log_.end()));
    if (self_ != kHostId) return true;
    forwards_.erase(std::remove_if(forwards_.begin(), forwards_.end(), [&](const Forward& one) { return one.to == from; }), forwards_.end());
    for (uint8_t i = 1; i < others_.size(); ++i) {
        const Other& who = others_[i];
        if (i == from || !who.isGone) continue;
        for (uint32_t n = std::max(who.log.first, have[i] == kUnknown ? 0 : have[i]); n < who.log.end(); ++n) forwards_.push_back({from, i, n});
    }
    return true;
}

// Forgets what everybody has.
void Delivery::trim() {
    const auto needed = [&](uint8_t whose, uint32_t unknown) {
        uint32_t least = kUnknown;
        for (uint8_t i = 0; i < others_.size(); ++i) {
            const Other& other = others_[i];
            if (i == self_ || i == whose || !other.here || other.isGone) continue;
            least = std::min(least, other.have[whose] == kUnknown ? unknown : other.have[whose]);
        }
        return least;
    };
    log_.drop(std::min(needed(self_, start_), cursor_));
    if (self_ == kHostId)
        for (uint8_t i = 1; i < others_.size(); ++i) others_[i].log.drop(needed(i, others_[i].log.first));
}

void Delivery::poll(const std::function<bool(uint8_t, const Bytes&)>& out, Clock::time_point now) {
    if (self_ == kEveryone) return;
    const double passed = std::chrono::duration<double>(now - polled_).count();
    polled_ = now;
    bytes_ = std::min(kMostBytes, bytes_ + passed * kBytes);
    count_ = std::min(kMostCount, count_ + passed * kCount);
    const bool asks = ask_ || (lacks() && now - asked_ >= kAskEvery);
    if (asks || tell_ || now - told_ >= kTellEvery) {
        Bytes message{kHave, asks};
        put32(message, log_.end());
        for (uint8_t i = 0; i < others_.size(); ++i) put32(message, i == self_ ? log_.end() : others_[i].next);
        if (!out(kEveryone, message)) return;
        tell_ = false;
        told_ = now;
        if (asks) {
            ask_ = false;
            asked_ = now;
            // What is still missing shows again when the next message comes, or with what they say every few seconds.
            for (Other& other : others_) if (!other.isGone) other.gap = false;
        }
    }
    const auto pass = [&](uint8_t to, const Bytes& message) {
        if (!out(to, message)) return false;
        bytes_ -= static_cast<double>(message.size());
        count_ -= 1;
        return true;
    };
    cursor_ = std::max(cursor_, log_.first);
    for (; cursor_ < log_.end() && bytes_ > 0 && count_ >= 1; ++cursor_) {
        const Bytes& from = log_.messages[cursor_ - log_.first];
        Bytes message{kNumbered};
        put32(message, cursor_);
        message.insert(message.end(), from.begin(), from.end());
        if (!pass(kEveryone, message)) return;
    }
    for (; cursor_ == log_.end() && !forwards_.empty() && bytes_ > 0 && count_ >= 1; forwards_.pop_front()) {
        const Forward& one = forwards_.front();
        const Log& log = others_[one.whose].log;
        if (one.number < log.first || one.number >= log.end()) continue;
        const Bytes& from = log.messages[one.number - log.first];
        Bytes message{kFor, one.whose};
        put32(message, one.number);
        message.insert(message.end(), from.begin(), from.end());
        if (!pass(one.to, message)) return;
    }
}

Delivery::Numbers Delivery::numbers() const {
    Numbers all;
    for (uint8_t i = 0; i < all.size(); ++i) all[i] = i == self_ ? log_.end() : others_[i].next;
    return all;
}

bool Delivery::startAt(const Numbers& numbers) {
    bool whole = true;
    for (uint8_t i = 0; i < numbers.size(); ++i) {
        if (numbers[i] == kUnknown) continue;
        Other& other = others_[i];
        if (other.next != kUnknown && other.next >= numbers[i]) {
            whole = whole && other.since <= numbers[i];
            continue;
        }
        other.next = other.since = numbers[i];
        other.gap = false;
    }
    return whole;
}

bool Delivery::lacks() const {
    return std::any_of(others_.begin(), others_.end(), [](const Other& other) { return other.gap && !other.ended; });
}

size_t Delivery::kept() const {
    size_t all = log_.messages.size();
    for (const Other& other : others_) all += other.log.messages.size();
    return all;
}

}  // namespace netplay
