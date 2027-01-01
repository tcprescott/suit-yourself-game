#include "fs_shared_log.h"

#include <cstdlib>
#include <cstring>

namespace SharedLog {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace lines {
constexpr const char* kRandom = "\"event\":\"shared_random\"";
constexpr const char* kTurn = "\"event\":\"shared_turn\"";
constexpr const char* kBack = "\"event\":\"shared_back\"";
constexpr const char* kCard = "\"event\":\"shared_card\"";
constexpr const char* kArcade = "\"event\":\"shared_arcade\"";
constexpr const char* kBid = "\"event\":\"shared_bid\"";
constexpr int64_t kMostCard = 128, kBidders = 3, kMostPrice = 99'999'999;

std::string Hex(const Hash& hash) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    for (const uint8_t byte : hash) {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

// What comes after "name": in the line.
const char* Find(const std::string& line, const char* name) {
    const std::string key = std::string("\"") + name + "\":";
    const std::size_t at = line.find(key);
    return at == std::string::npos ? nullptr : line.c_str() + at + key.size();
}

std::optional<int64_t> Number(const std::string& line, const char* name) {
    const char* const text = Find(line, name);
    if (text == nullptr) return {};
    char* end;
    const int64_t number = std::strtoll(text, &end, 10);
    return end == text ? std::nullopt : std::optional(number);
}

std::optional<Hash> ReadHash(const std::string& line, const char* name) {
    const char* text = Find(line, name);
    if (text == nullptr || *text++ != '"') return {};
    Hash hash{};
    for (std::size_t i = 0; i < hash.size() * 2; ++i, ++text) {
        const char c = *text;
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return {};
        hash[i / 2] = static_cast<uint8_t>(hash[i / 2] << 4 | digit);
    }
    return hash;
}

std::optional<uint32_t> Decisions(const std::string& line) {
    const auto number = Number(line, "decisions");
    return number && *number >= 0 && *number <= UINT32_MAX ? std::optional(static_cast<uint32_t>(*number)) : std::nullopt;
}
bool Is(const std::string& line, const char* event) { return line.find(event) != std::string::npos; }
} // namespace lines

void Recorder::clear() {
    held_.reset();
    arcade_.reset();
}

void Recorder::random(uint32_t decisions, int mode, const RandomState& state) {
    if (held_ && (held_->decisions != decisions || held_->mode != mode)) end();
    held_ = Random{decisions, mode, state};
}

void Recorder::end() {
    if (!held_) return;
    std::string words;
    for (const uint32_t word : held_->state) words += (words.empty() ? "" : ",") + std::to_string(word);
    line_(std::string(lines::kRandom) + ",\"decisions\":" + std::to_string(held_->decisions) + ",\"mode\":" + std::to_string(held_->mode) + ",\"random\":[" + words + "]");
    held_.reset();
}

void Recorder::turn(uint32_t decisions) { line_(std::string(lines::kTurn) + ",\"decisions\":" + std::to_string(decisions)); }

void Recorder::back(uint32_t decisions) {
    // The turn can bring the same numbers again, so those that were held back stay hidden, unless they are older than it.
    if (held_ && held_->decisions > decisions) held_.reset();
    arcade_.reset();
    line_(std::string(lines::kBack) + ",\"decisions\":" + std::to_string(decisions));
}

void Recorder::card(uint32_t card) { line_(std::string(lines::kCard) + ",\"card\":" + std::to_string(card)); }

void Recorder::bid(int bidder, uint32_t price) {
    line_(std::string(lines::kBid) + ",\"bidder\":" + std::to_string(bidder) + ",\"price\":" + std::to_string(price));
}

void Recorder::arcadeOpens(const Hash& layout) { arcade_ = Arcade{layout, {}}; }
void Recorder::arcadeChoice(const Hash& drawn) {
    if (arcade_) arcade_->choice = drawn;
}
void Recorder::arcadeEnds() {
    if (!arcade_) return;
    line_(std::string(lines::kArcade) + ",\"layout\":\"" + lines::Hex(arcade_->layout) + "\"" +
          (arcade_->choice ? ",\"choice\":\"" + lines::Hex(*arcade_->choice) + "\"" : ""));
    arcade_.reset();
}

void Recorded::add(const std::string& line) {
    if (lines::Is(line, lines::kRandom)) {
        const auto decisions = lines::Decisions(line);
        const auto mode = lines::Number(line, "mode");
        const char* text = lines::Find(line, "random");
        if (!decisions || !mode || text == nullptr || *text != '[') return;
        RandomState state;
        for (uint32_t& word : state) {
            char* end;
            word = static_cast<uint32_t>(std::strtoull(++text, &end, 10));
            if (end == text) return;
            text = end;
        }
        random[{*decisions, static_cast<int>(*mode)}] = state;
    } else if (lines::Is(line, lines::kCard)) {
        if (const auto card = lines::Number(line, "card"); card && *card >= 1 && *card <= lines::kMostCard) cards.push_back(static_cast<uint8_t>(*card));
    } else if (lines::Is(line, lines::kArcade)) {
        if (const auto layout = lines::ReadHash(line, "layout")) arcades.push_back({*layout, lines::ReadHash(line, "choice")});
    } else if (lines::Is(line, lines::kBid)) {
        const auto frame = lines::Number(line, "frame"), bidder = lines::Number(line, "bidder"), price = lines::Number(line, "price");
        if (!frame || !bidder || !price || *bidder < kAuctionOver || *bidder >= lines::kBidders || *price < 0 || *price > lines::kMostPrice) return;
        bids.push_back({static_cast<uint32_t>(*frame), static_cast<int>(*bidder), static_cast<uint32_t>(*price)});
    }
}

void Recorded::cut(const Size& then, uint32_t decisions) {
    cards.resize(then.cards);
    arcades.resize(then.arcades);
    bids.resize(then.bids);
    std::erase_if(random, [&](const auto& entry) { return entry.first.first > decisions; });
}

std::optional<uint32_t> TurnIn(const std::string& line) { return lines::Is(line, lines::kTurn) ? lines::Decisions(line) : std::nullopt; }
std::optional<uint32_t> BackIn(const std::string& line) { return lines::Is(line, lines::kBack) ? lines::Decisions(line) : std::nullopt; }

} // namespace SharedLog
