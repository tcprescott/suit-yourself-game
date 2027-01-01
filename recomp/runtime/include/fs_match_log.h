// The match log: an optional record of everything that happens in a match. See recomp/docs/match-log.md.
// Everything here runs on the game thread, except DrawSettings. All of it returns at once while the log is off.
#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace MatchLog {

// A number that goes with an event. The names "player" and "square" get the player's or square's name in the text.
using Fact = std::pair<const char*, int>;

// Wrap a rule of the game in one of these, and what the rule changes on the board is logged as its doing:
//   MatchLog::Step step("sell", {{"square", square}});
// Only the outermost one counts when rules use each other. Anything that changes outside a step is found by Tick.
class Step {
public:
    Step(const char* event, std::initializer_list<Fact> facts);
    ~Step();
    void Add(Fact fact);    // one that is only known afterwards
    Step(const Step&) = delete;
    Step& operator=(const Step&) = delete;

private:
    const char* event_;
    std::vector<Fact> facts_;
    bool counted_;
};

// Something that happened without changing the board.
void Event(const char* event, std::initializer_list<Fact> facts);
// A decision by a player, a computer player or the network: Game::ST_PROGRESS_STREAM_DATA.
void Decision(uint32_t data);
// Only for the .jsonl: a line without its braces and its frame.
void Data(const std::string& json);
// A mod changed the game's answer. Rules are also asked by screens and computer players that only plan ahead, so
// this counts only inside a step, where the answer is used.
void ModChanged(const char* event, int player, int before, int after);

// The player's name in the match settings, or "Player 1", for seats from 0.
std::string PlayerName(int player);

// Around the match: before anything of it exists, after each frame of it, and before it is taken down.
void MatchStarting();
void Tick(uint32_t progress);
void MatchEnding();

// The name of a player (0 to 3), and of the board the match is on. These work without the log too.
std::string PlayerName(int player);
std::string BoardName();

// The same for one of the game's own boards, and for a square (without its number), a district and a kind of square.
std::string NameOfBoard(int map);
std::string NameOfSquare(int square);
std::string NameOfDistrict(int district);
std::string NameOfType(int type);

// Where the logs are.
std::filesystem::path Folder();

// Whether matches are written down.
bool IsOn();
void SetOn(bool on);

// The "Match log" window, opened from the menu bar (F10): the switch, and the matches to play again.
void DrawSettings();

} // namespace MatchLog
