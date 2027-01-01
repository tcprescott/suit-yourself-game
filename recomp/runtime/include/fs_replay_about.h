// What a match log says about its match, for the list of replays. This file knows nothing of the game, so that it can be
// tested without it. See recomp/docs/match-log.md.
#pragma once

#include <array>
#include <charconv>
#include <ctime>
#include <string>
#include <string_view>

namespace Replay {

struct About {
    std::string board;
    std::time_t time = 0;                  // when it began, or 0
    bool easy = false;
    int target = 0, turns = 0;             // 0 when the log doesn't say
    std::array<std::string, 4> names;
    std::array<int, 4> worth{};            // at the end
};

// The text after a name and a colon, up to its closing quote.
inline std::string TextAt(std::string_view line, size_t at) {
    std::string out;
    if (at >= line.size() || line[at] != '"') return out;
    for (++at; at < line.size() && line[at] != '"'; ++at) {
        if (line[at] == '\\' && at + 1 < line.size()) ++at;
        out += line[at];
    }
    return out;
}
inline long long NumberAt(std::string_view line, std::string_view name, size_t from = 0) {
    long long number = 0;
    if (const size_t at = line.find(name, from); at != std::string_view::npos) std::from_chars(line.data() + at + name.size(), line.data() + line.size(), number);
    return number;
}

// `first` is the log's first line, and `end` its last few thousand bytes, which may begin in the middle of a line.
inline About AboutLog(std::string_view first, std::string_view end) {
    About about;
    const auto after = [&](std::string_view name) {
        const size_t at = first.find(name);
        return at == std::string_view::npos ? first.size() : at + name.size();
    };
    about.board = TextAt(first, after("\"board_name\":"));
    about.time = static_cast<std::time_t>(NumberAt(first, "\"time\":"));
    about.easy = TextAt(first, after("\"rules\":")) == "easy";
    about.target = static_cast<int>(NumberAt(first, "\"target\":"));
    size_t at = after("\"players\":[");
    for (std::string& name : about.names) {
        name = TextAt(first, at);
        for (++at; at < first.size() && first[at] != '"'; ++at)
            if (first[at] == '\\') ++at;
        at += 2;    // the quote and the comma
    }
    if (const size_t turn = end.rfind("\"event\":\"turn\",\"turn\":"); turn != std::string_view::npos) about.turns = static_cast<int>(NumberAt(end, "\"turn\":", turn + 14));
    if (size_t standings = end.rfind("\"standings\":["); standings != std::string_view::npos)
        for (int& worth : about.worth) {
            standings = end.find("\"net_worth\":", standings + 1);
            if (standings == std::string_view::npos) break;
            worth = static_cast<int>(NumberAt(end, "\"net_worth\":", standings));
        }
    return about;
}

} // namespace Replay
