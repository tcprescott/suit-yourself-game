// See fs_audience_vote.h.
#include "fs_audience_vote.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

namespace FsAudience {
namespace vote {    // named, because the runtime's files are compiled together
constexpr std::size_t kHead = 4;    // the words before the bytes: number, closes, due, how many bytes

void Put(std::string& out, std::string_view text) {
    out += static_cast<char>(text.size());
    out += text;
}

struct Reader {
    const std::string& bytes;
    std::size_t at = 0;
    bool good = true;
    unsigned byte() {
        if (at < bytes.size()) return static_cast<unsigned char>(bytes[at++]);
        good = false;
        return 0;
    }
    std::string text(std::size_t most) {
        const std::size_t size = byte();
        if (size == 0 || size > most || size > bytes.size() - at) good = false;
        if (!good) return {};
        at += size;
        return bytes.substr(at - size, size);
    }
};
} // namespace vote

std::vector<uint32_t> Pack(const Kept& kept) {
    std::string bytes;
    vote::Put(bytes, kept.question.name);
    vote::Put(bytes, kept.question.text);
    for (const auto& choice : kept.question.choices) {
        if (const auto* player = std::get_if<scripting::Player>(&choice)) (bytes += '\0') += static_cast<char>(player->index);
        else vote::Put(bytes, std::get<std::string>(choice));
    }
    std::vector<uint32_t> words{kept.number, static_cast<uint32_t>(kept.closes), kept.due ? 1u : 0u, static_cast<uint32_t>(bytes.size())};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i % 4 == 0) words.push_back(0);
        words.back() |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[i])) << (i % 4 * 8);
    }
    return words;
}

std::optional<Kept> Unpack(const std::vector<uint32_t>& words) {
    if (words.size() < vote::kHead || words[2] > 1 || words[3] > (words.size() - vote::kHead) * 4 || (words[3] + 3) / 4 != words.size() - vote::kHead) return std::nullopt;
    std::string bytes;
    for (std::size_t i = 0; i < words[3]; ++i) bytes += static_cast<char>(words[vote::kHead + i / 4] >> (i % 4 * 8));
    Kept kept{words[0], static_cast<int32_t>(words[1]), words[2] == 1, {}};
    vote::Reader in{bytes};
    kept.question.name = in.text(scripting::kLongestQuestionName);
    kept.question.text = in.text(scripting::kLongestQuestion);
    while (in.good && in.at < bytes.size()) {
        if (bytes[in.at] != 0) {
            kept.question.choices.emplace_back(in.text(scripting::kLongestChoice));
            continue;
        }
        in.byte();
        const unsigned player = in.byte();
        in.good = in.good && player < 4;
        kept.question.choices.emplace_back(scripting::Player{static_cast<int>(player)});
    }
    const std::size_t choices = kept.question.choices.size();
    return in.good && choices >= 2 && choices <= scripting::kMostChoices ? std::optional(std::move(kept)) : std::nullopt;
}

std::size_t Winner(const Votes& votes, const std::vector<bool>& possible, uint64_t chance) {
    const std::size_t count = std::min(possible.size(), votes.size());
    const bool any = std::find(possible.begin(), possible.end(), true) != possible.end();
    std::vector<std::size_t> best;
    for (std::size_t i = 0; i < count; ++i) {
        if (any && !possible[i]) continue;
        if (!best.empty() && votes[i] < votes[best.front()]) continue;
        if (!best.empty() && votes[i] > votes[best.front()]) best.clear();
        best.push_back(i);
    }
    return best.empty() ? 0 : best[chance % best.size()];
}

std::optional<std::pair<uint32_t, Votes>> FromLog(const std::string& line) {
    if (line.find("\"event\":\"audience\"") == std::string::npos) return std::nullopt;
    const auto number = [&line](const char* name) -> std::optional<uint32_t> {
        const std::string key = std::string("\"") + name + "\":";
        const std::size_t at = line.find(key);
        if (at == std::string::npos) return std::nullopt;
        const char* const text = line.c_str() + at + key.size();
        char* end;
        const unsigned long long value = std::strtoull(text, &end, 10);
        return *text >= '0' && *text <= '9' && value <= 0xFFFFFFFFu ? std::optional(static_cast<uint32_t>(value)) : std::nullopt;
    };
    const auto question = number("question");
    if (!question) return std::nullopt;
    Votes votes{};
    for (std::size_t i = 0; i < votes.size(); ++i) {
        const auto value = number(kVotesFor[i]);
        if (!value || *value > 0xFFFF) return std::nullopt;
        votes[i] = static_cast<uint16_t>(*value);
    }
    return std::pair{*question, votes};
}

} // namespace FsAudience
