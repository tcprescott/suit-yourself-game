// The settings of a match in one text, so that everyone plays by the same ones: the board, the rules, the speed and
// the mods. A tournament's organiser shares it as a file. See README.md for the format.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace matchsetup {

constexpr int kVersion = 1;
constexpr std::size_t kMostBytes = 4u << 20;    // of the whole text
constexpr std::size_t kMostLayouts = 255;    // what a switch square can count
constexpr std::size_t kMostMods = 32;
constexpr std::size_t kMostModBytes = 256u << 10;    // what libs/scripting accepts

enum class Rules { Standard, Easy };
enum class TurnOrder { Drawn, AsPicked };
enum class Arcade { All, RoundTheBlocks };
enum class VacantPlots { None, Some, Half, All };
enum class Chat { Normal, Fast, None };    // in the order of the game's own options

// A board that isn't on the disc, whole: the text of its .yaml file, and its .frb files by name without ".frb".
struct CustomBoard {
    std::string settings;
    std::map<std::string, std::vector<std::uint8_t>> layouts;
};

struct Mod {
    std::string name, source;
};

struct Setup {
    std::string name;    // of the tournament; one line
    std::string notes;   // for the players; may be empty

    Rules rules = Rules::Standard;
    int board = 0;                              // 0 to 17, in the order of boardNames()
    std::optional<CustomBoard> customBoard;     // instead of `board`
    int target = 10000;
    std::optional<int> cash;                    // to start with; without one, what the board gives
    int bankruptcies = 1;                       // how many end the match, 1 to 3
    TurnOrder turnOrder = TurnOrder::Drawn;
    Arcade arcade = Arcade::All;
    bool computerTrades = true;                 // whether computer players offer to trade shops
    VacantPlots vacantPlots = VacantPlots::None;    // Standard Rules only, as in the game's own menu

    int speed = 1;          // 1 to 3 times the original
    int moveSeconds = 0;    // for a whole turn, online; 0 is no limit
    int extraSeconds = 120;    // that a player gets when that is up; 0 is none
    int extraEvery = 4;        // after how many turns they get it again
    int tradeOffers = 0;    // that a player may make to the same player per turn, up to 9; 0 is no limit

    std::optional<Chat> chat;    // what the characters say; without one, each player's own choice, and Normal online

    std::vector<Mod> mods;  // exactly these run, in this order
};

// The boards on the disc, in the game's order.
const std::vector<std::string>& boardNames();

struct ReadResult {
    std::optional<Setup> setup;    // empty if the text can't be used
    std::string error;             // why, when it is empty
};

// The text may come from a stranger: every number, name and size is checked, and a setting that this version doesn't
// know is an error, because the match would not be the one that the organiser meant.
ReadResult read(const std::string& text);
// What is wrong with a setup, or nothing.
std::string check(const Setup& setup);
// Reads back as the same setup, provided that check() finds nothing.
std::string write(const Setup& setup);

// Whether a name can be used for a file inside a folder on every system, without leading out of it.
bool isPlainName(const std::string& name);

} // namespace matchsetup
