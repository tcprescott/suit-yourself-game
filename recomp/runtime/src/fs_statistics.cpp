#include "fs_statistics.h"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace FsStatistics {
namespace {
constexpr std::string_view kStart = "match";
constexpr int kMostFaces = 99;
constexpr std::size_t kMostPlayers = 4;

// Names come from players and boards, so they must not end a field or the line.
std::string OneLine(std::string text) {
    for (char& c : text)
        if (static_cast<unsigned char>(c) < ' ') c = ' ';
    return text;
}

template <class Number> bool ToNumber(std::string_view text, Number& number) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc{} && end == text.data() + text.size();
}

// Takes what is before the next `mark` off the front.
std::string_view Take(std::string_view& text, char mark) {
    const std::size_t at = text.find(mark);
    const std::string_view part = text.substr(0, at);
    text = at == std::string_view::npos ? std::string_view{} : text.substr(at + 1);
    return part;
}

// CHARACTER|WORTH|ROLLS,ROLLS...|NAME
std::optional<Player> ReadPlayer(std::string_view text) {
    Player player;
    if (std::ranges::count(text, '|') < 3) return std::nullopt;
    if (!ToNumber(Take(text, '|'), player.character) || !ToNumber(Take(text, '|'), player.worth)) return std::nullopt;
    for (std::string_view rolls = Take(text, '|'); !rolls.empty();) {
        int times = 0;
        if (!ToNumber(Take(rolls, ','), times) || times < 0 || times > 1'000'000 || player.rolls.size() >= kMostFaces) return std::nullopt;
        player.rolls.push_back(times);
    }
    player.character = std::max(player.character, -1);
    player.name = text;
    return player;
}

template <class Part, class Same> Part& Find(std::vector<Part>& parts, Same same) {
    const auto found = std::ranges::find_if(parts, same);
    return found != parts.end() ? *found : parts.emplace_back();
}
} // namespace

std::string Write(const Match& match) {
    std::string line(kStart);
    const auto add = [&](const char* name, const std::string& value) { line += '\t' + std::string(name) + '=' + OneLine(value); };
    add("time", std::to_string(match.time));
    if (match.seconds >= 0) add("seconds", std::to_string(match.seconds));
    add("save", match.save);
    add("board", match.board);
    add("name", match.boardName);
    add("rules", match.easy ? "easy" : "standard");
    add("target", std::to_string(match.target));
    add("rounds", std::to_string(match.rounds));
    add("die", std::to_string(match.die));
    add("rolls", match.allRolls ? "all" : "some");
    add("own", std::to_string(match.own + 1));
    add("players", std::to_string(match.players.size()));    // tells a line that was cut off
    for (const Player& player : match.players) {
        std::string rolls;
        for (const int times : player.rolls) rolls += (rolls.empty() ? "" : ",") + std::to_string(times);
        add("player", std::to_string(player.character) + '|' + std::to_string(player.worth) + '|' + rolls + '|' + player.name);
    }
    return line;
}

std::optional<Match> Read(const std::string& line) {
    std::string_view rest = line;
    while (!rest.empty() && (rest.back() == '\r' || rest.back() == '\n')) rest.remove_suffix(1);
    if (Take(rest, '\t') != kStart) return std::nullopt;
    Match match;
    bool good = true;
    std::size_t players = 0;
    while (!rest.empty()) {
        std::string_view value = Take(rest, '\t');
        const std::string_view name = Take(value, '=');
        if (name == "time") good &= ToNumber(value, match.time);
        else if (name == "seconds") good &= ToNumber(value, match.seconds);
        else if (name == "save") match.save = value;
        else if (name == "board") match.board = value;
        else if (name == "name") match.boardName = value;
        else if (name == "rules") match.easy = value == "easy";
        else if (name == "target") good &= ToNumber(value, match.target);
        else if (name == "rounds") good &= ToNumber(value, match.rounds);
        else if (name == "die") good &= ToNumber(value, match.die);
        else if (name == "rolls") match.allRolls = value == "all";
        else if (name == "own") good &= ToNumber(value, match.own) && match.own >= 1 && match.own <= static_cast<int>(kMostPlayers) && (--match.own, true);
        else if (name == "players") good &= ToNumber(value, players);
        else if (name == "player") {
            auto player = ReadPlayer(value);
            good &= player.has_value();
            if (player) match.players.push_back(std::move(*player));
        }
    }
    match.seconds = std::max(match.seconds, -1);
    if (!good || match.die < 1 || match.die > kMostFaces || players > kMostPlayers || match.players.size() != players) return std::nullopt;
    if (static_cast<std::size_t>(match.own) >= match.players.size()) return std::nullopt;
    return match;
}

int Rolls(const Player& player) {
    int rolls = 0;
    for (const int times : player.rolls) rolls += times;
    return rolls;
}
double Average(const Player& player) {
    const int rolls = Rolls(player);
    double sum = 0;
    for (std::size_t i = 0; i < player.rolls.size(); ++i) sum += static_cast<double>(i + 1) * player.rolls[i];
    return rolls == 0 ? 0 : sum / rolls;
}

Overview Sum(const std::vector<Match>& matches) {
    Overview sum;
    int places = 0, streak = 0, timed = 0;
    std::int64_t seconds = 0;
    for (const Match& match : matches) {
        ++sum.matches;
        places += match.own + 1;
        const int worth = match.players[static_cast<std::size_t>(match.own)].worth;
        sum.worth = sum.matches == 1 ? worth : std::max(sum.worth, worth);
        streak = match.own == 0 ? streak + 1 : 0;
        sum.streak = std::max(sum.streak, streak);
        if (match.own == 0) {
            ++sum.victories;
            if (match.rounds > 0 && (sum.quickest == 0 || match.rounds < sum.quickest)) sum.quickest = match.rounds;
        }
        if (match.seconds >= 0) {
            ++timed;
            seconds += match.seconds;
        }
    }
    if (sum.matches > 0) sum.place = static_cast<double>(places) / sum.matches;
    if (timed > 0) sum.seconds = static_cast<int>(seconds / timed);
    return sum;
}

std::vector<Board> Boards(const std::vector<Match>& matches) {
    std::vector<Board> boards;
    for (const Match& match : matches) {
        Board& board = Find(boards, [&](const Board& b) { return b.key == match.board; });
        const int worth = match.players[static_cast<std::size_t>(match.own)].worth;
        board.worth = board.matches == 0 ? worth : std::max(board.worth, worth);
        board.key = match.board;
        board.name = match.boardName;    // the latest one, when it has changed
        ++board.matches;
        board.victories += match.own == 0;
    }
    std::ranges::stable_sort(boards, [](const Board& a, const Board& b) { return a.matches != b.matches ? a.matches > b.matches : a.victories > b.victories; });
    return boards;
}

std::vector<Opponent> Opponents(const std::vector<Match>& matches) {
    std::vector<Opponent> opponents;
    for (const Match& match : matches)
        for (std::size_t i = 0; i < match.players.size(); ++i) {
            if (static_cast<int>(i) == match.own) continue;
            const Player& player = match.players[i];
            // Computer players are known by their character, because its name depends on the language.
            Opponent& opponent = Find(opponents, [&](const Opponent& o) { return o.character == player.character && (o.character >= 0 || o.name == player.name); });
            opponent.character = player.character;
            opponent.name = player.name;
            ++opponent.matches;
            ++(static_cast<int>(i) > match.own ? opponent.behind : opponent.ahead);
        }
    std::ranges::stable_sort(opponents, [](const Opponent& a, const Opponent& b) { return a.matches > b.matches; });
    return opponents;
}

Dice OwnDice(const std::vector<Match>& matches) {
    Dice dice;
    double sum = 0, fair = 0;
    for (const Match& match : matches) {
        const Player& player = match.players[static_cast<std::size_t>(match.own)];
        const int rolls = Rolls(player);
        if (rolls == 0) continue;
        const std::size_t die = std::max(static_cast<std::size_t>(match.die), player.rolls.size());
        if (dice.faces.size() < die) dice.faces.resize(die);
        for (std::size_t i = 0; i < player.rolls.size(); ++i) dice.faces[i].times += player.rolls[i];
        for (int i = 0; i < match.die; ++i) dice.faces[static_cast<std::size_t>(i)].fair += static_cast<double>(rolls) / match.die;
        dice.rolls += rolls;
        sum += Average(player) * rolls;
        fair += (match.die + 1) / 2.0 * rolls;
    }
    if (dice.rolls > 0) {
        dice.average = sum / dice.rolls;
        dice.fairAverage = fair / dice.rolls;
    }
    return dice;
}

} // namespace FsStatistics
