// Checks whether a board will work in the game.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "boardfile/board.h"

namespace boardfile {

enum class Severity {
    Info,    // normal on many boards, but worth showing in an editor
    Warning, // loads, but probably not what the author meant
    Error,   // breaks a limit of the game, or refers to something missing
};

enum class IssueCode {
    NoLayouts,
    TooManyLayouts,
    LayoutsTooLarge,
    LayoutSquareCountDiffers,
    LayoutSettingsIgnored,
    NoSwitch,
    LayoutNeverUsed,
    TooFewSquares,
    TooManySquares,
    BadDiceRoll,
    AmountTooLarge,
    BadLoopMode,
    UnknownSquareType,
    EventSquareUnsupported,
    BadVentureCard,
    NoBank,
    StartIsNotBank,
    BadDistrict,
    EmptyDistrict,
    TooFewShops,
    TooManyShops,
    ShopsNotShown,
    MissingSquare,
    TooManyDestinations,
    DuplicateEntry,
    UnusedDestinations,
    DeadEnd,
    NoPaths,
    EntersAlleyEnd,
    FarAway,
    BadWarpTarget,
    BadLiftTarget,
    SwitchCycleTooLong,
    NoShops,
    TooFewDistricts,
    WarpToItself,
    CardNeedsDistricts,
    CardNeedsSquare,
    Stranded,       // a player can stand here with no way on
    OutOfReach,     // no path from the start leads here
    BankOutOfReach,
    NoWayBack,      // players get here, but not back to the bank
    MissingSuit,
    LowTarget,      // these are from checkSettings
    HighTarget,
    LiftBackground,
};

const char* issueCodeName(IssueCode code);

struct Issue {
    Severity severity;
    IssueCode code;
    int layout; // index into the layouts, or -1 for the board as a whole
    int square; // square number, or -1
    std::string message;
};

// What the running game can handle.
struct Limits {
    std::size_t squares = 87; // 88 or more overflow the minimap and quick saves
    int districts = 12;
    int minShopsPerDistrict = 3;
    int maxShopsPerDistrict = 7; // the district screen crashes with 8
    int shownShopsPerDistrict = 6; // the district screen leaves out the rest
    std::size_t layouts = 4;
    std::size_t layoutBytes = 0x4000; // all layouts together
    bool eventSquares = false;
    // The original game cycles a switch through 4 layouts if its number is 4,
    // and through 2 otherwise. With this set, the number is the cycle length.
    bool anySwitchCycle = false;

    static Limits originalGame() { return {}; }
    // Discs built with the community's CSMM 7.4 and its default mods.
    static Limits csmm();
    // The same limits with the FortuneStreetFixes mods Board128Squares and
    // EightShopDistricts applied. Beyond these, the board data itself is damaged.
    Limits withBigBoardFixes() const;
};

enum class RuleSet {
    Standard,
    Easy, // no districts or stocks, so district limits do not apply
};

// Venture cards (1 to 128) that choose one of the districts. Easy Rules have none, and the game stops on such a card.
// Its own deck for Easy Rules leaves them out.
bool cardNeedsDistricts(int card);

// Number of layouts that a switch with this number cycles through.
int switchCycleLength(int param, const Limits& limits);

// `layouts` holds one entry for a normal board, and one per switch state, in
// order, for a board with switches.
std::vector<Issue> checkBoard(const std::vector<Board>& layouts, const Limits& limits = {},
                              RuleSet rules = RuleSet::Standard);
std::vector<Issue> checkBoard(const Board& board, const Limits& limits = {},
                              RuleSet rules = RuleSet::Standard);

bool hasErrors(const std::vector<Issue>& issues);

} // namespace boardfile
