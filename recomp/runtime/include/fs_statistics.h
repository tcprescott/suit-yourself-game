// What the "More records" pages say, worked out from a list of finished matches, and the line of text that keeps one.
// It knows nothing about the game's memory; hle/fs_statistics_match.cpp notes the matches and hle/fs_statistics_page.cpp
// shows the pages. See recomp/docs/statistics.md.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace FsStatistics {

struct Player {
    int character = -1;          // of a computer player, or -1 for a person
    std::string name;            // in UTF-8
    int worth = 0;               // net worth at the end
    std::vector<int> rolls;      // how often the die showed 1, 2 and so on
};

struct Match {
    std::int64_t time = 0;       // when it ended, in seconds since 1970
    int seconds = -1;            // how long it took, or -1 when that isn't known
    std::string board;           // which board it is, whatever the language: the game's number or a custom board's folder
    std::string boardName;
    bool easy = false;
    int target = 0, rounds = 0;
    std::string save;            // whose match it is
    int die = 6;                 // the largest number of the die
    bool allRolls = true;        // false when the first rolls are missing
    std::vector<Player> players; // the first one won
    int own = 0;                 // which of them is the player whose save it is
};

// One line of the file, without its end. What is unknown in a line is skipped, so later versions can add to it.
std::string Write(const Match& match);
std::optional<Match> Read(const std::string& line);

struct Overview {
    int matches = 0, victories = 0, streak = 0;    // streak: the most victories in a row
    double place = 0;                              // the average, from 1
    int worth = 0;                                 // the highest at the end of a match
    int quickest = 0;                              // rounds of the shortest victory, or 0 without one
    int seconds = -1;                              // the average of the matches whose time is known
};
Overview Sum(const std::vector<Match>& matches);

struct Board {
    std::string key, name;
    int matches = 0, victories = 0, worth = 0;
};
std::vector<Board> Boards(const std::vector<Match>& matches);    // the one played most first

struct Opponent {
    int character = -1;
    std::string name;
    int matches = 0, behind = 0, ahead = 0;    // how often they ended behind the player, and ahead
};
std::vector<Opponent> Opponents(const std::vector<Match>& matches);

struct Dice {
    struct Face {
        int times = 0;
        double fair = 0;    // how often a fair die would have shown it, in as many rolls
    };
    std::vector<Face> faces;
    int rolls = 0;
    double average = 0, fairAverage = 0;
};
Dice OwnDice(const std::vector<Match>& matches);

int Rolls(const Player& player);
double Average(const Player& player);    // 0 without rolls

} // namespace FsStatistics
