// The "More records" pages: a finished match in one line of text and back, and what is worked out from several.
// With: recomp/runtime/src/fs_statistics.cpp
#include "fs_statistics.h"

#include <cmath>
#include <cstdio>

using namespace FsStatistics;

namespace {
int failures = 0;
#define CHECK(what) do { if (!(what)) { std::printf("line %d: %s\n", __LINE__, #what); ++failures; } } while (false)
bool Near(double a, double b) { return std::abs(a - b) < 1e-9; }

Match Made(const char* board, int own, int worth, int rounds, int seconds, std::vector<int> rolls, int die = 6) {
    Match match;
    match.time = 1798800000;
    match.board = board;
    match.boardName = std::string("Name of ") + board;
    match.save = "0/1";
    match.rounds = rounds;
    match.seconds = seconds;
    match.die = die;
    match.own = own;
    match.players = {{12, "Mario", 9000, {1, 2}}, {3, "Slime", 8000, {}}, {-1, "Ben", 7000, {}}};
    match.players.insert(match.players.begin() + own, {-1, "Anna", worth, std::move(rolls)});
    return match;
}

void Lines() {
    Match match = Made("custom/caf\xC3\xA9", 1, -250, 31, 3120, {3, 0, 2, 1, 1, 4});
    match.boardName = "Tab\tand\nline = | \"quote\"";
    match.players[0].name = "a|b=c";
    match.easy = true;
    match.target = 12000;
    match.allRolls = false;
    const std::string line = Write(match);
    CHECK(line.find('\n') == std::string::npos);
    const auto read = Read(line + "\r\n");
    CHECK(read.has_value());
    if (!read) return;
    CHECK(read->time == match.time && read->seconds == 3120 && read->board == match.board && read->save == "0/1");
    CHECK(read->boardName == "Tab and line = | \"quote\"");
    CHECK(read->easy && read->target == 12000 && read->rounds == 31 && read->die == 6 && !read->allRolls && read->own == 1);
    CHECK(read->players.size() == 4 && read->players[0].name == "a|b=c" && read->players[0].character == 12);
    CHECK(read->players[1].worth == -250 && read->players[1].rolls == match.players[1].rolls && read->players[1].character == -1);
    CHECK(read->players[2].rolls.empty());
    CHECK(Write(*read) == line);

    // Without the time it took, and with something that only a later version knows.
    match.seconds = -1;
    const auto later = Read(Write(match) + "\tweather=rain\tnothing");
    CHECK(later && later->seconds == -1);
    // A line that was cut off or changed by hand counts as none. It must never stop the game.
    for (std::size_t length = 0; length < line.size(); ++length) Read(line.substr(0, length));
    for (const char* bad : {"", "match", "match\town=1", "hello\town=1\tplayer=1|2||x", "match\town=0\tplayers=1\tplayer=1|2||x", "match\town=2\tplayers=1\tplayer=1|2||x", "match\town=1\tplayers=1\tplayer=1|2",
                            "match\town=1\tplayers=1\tdie=0\tplayer=1|2||x", "match\town=1\tplayers=1\tplayer=1|2|3,-1|x", "match\town=99999999999\tplayers=1\tplayer=1|2||x", "match\town=1\tplayers=5\tplayer=1|2||a\tplayer=1|2||b\tplayer=1|2||c\tplayer=1|2||d\tplayer=1|2||e"})
        CHECK(!Read(bad));
    CHECK(!Read("match\town=1\tplayers=2\tplayer=1|2||x"));    // cut off
    CHECK(Read("match\town=1\tplayers=1\tplayer=1|2||x"));
}

void Pages() {
    CHECK(Sum({}).matches == 0 && Sum({}).seconds == -1 && Boards({}).empty() && Opponents({}).empty() && OwnDice({}).faces.empty());
    const std::vector<Match> matches = {Made("1", 0, 12000, 40, 3600, {1, 0, 0, 0, 0, 1}), Made("2", 0, 15000, 25, -1, {0, 0, 0, 0, 0, 0}), Made("2", 3, 4000, 20, 1800, {2, 2}),
                                        Made("2", 0, 11000, 50, 600, {0, 0, 0, 0, 0, 0, 0, 4}, 8)};
    const Overview sum = Sum(matches);
    CHECK(sum.matches == 4 && sum.victories == 3 && sum.streak == 2 && sum.worth == 15000 && sum.quickest == 25 && sum.seconds == 2000);
    CHECK(Near(sum.place, 7.0 / 4));
    CHECK(Sum({Made("1", 2, -5, 3, 1, {})}).worth == -5 && Sum({Made("1", 2, -5, 3, 1, {})}).quickest == 0);

    const auto boards = Boards(matches);
    CHECK(boards.size() == 2 && boards[0].key == "2" && boards[0].matches == 3 && boards[0].victories == 2 && boards[0].worth == 15000);
    CHECK(boards[1].name == "Name of 1" && boards[1].matches == 1);

    const auto opponents = Opponents(matches);
    CHECK(opponents.size() == 3);
    for (const Opponent& opponent : opponents) CHECK(opponent.matches == 4 && opponent.behind == 3 && opponent.ahead == 1);
    // A computer's character keeps its row in another language; a person with a character's name has one of their own.
    Match french = Made("1", 0, 1, 1, 1, {});
    french.players[1].name = "Mario (fr)";
    french.players[3].name = "Mario";
    const auto named = Opponents({matches[0], french});
    CHECK(named.size() == 4 && named[0].matches == 2 && named[0].name == "Mario (fr)");

    // Three matches with rolls: 2 and 4 with six faces, 4 with eight.
    const Dice dice = OwnDice(matches);
    CHECK(dice.rolls == 10 && dice.faces.size() == 8 && dice.faces[0].times == 3 && dice.faces[1].times == 2 && dice.faces[5].times == 1 && dice.faces[7].times == 4);
    CHECK(Near(dice.faces[0].fair, 1 + 0.5) && Near(dice.faces[7].fair, 0.5));
    CHECK(Near(dice.average, (1 + 6 + 2 * 1 + 2 * 2 + 4 * 8) / 10.0) && Near(dice.fairAverage, (6 * 3.5 + 4 * 4.5) / 10));
    CHECK(Near(Average(matches[2].players[3]), 1.5) && Average(matches[1].players[0]) == 0);
}
} // namespace

int main() {
    Lines();
    Pages();
    if (failures == 0) std::printf("finished matches and their records: passed\n");
    return failures == 0 ? 0 : 1;
}
