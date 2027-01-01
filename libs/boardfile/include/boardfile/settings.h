// Reads and writes the .yaml settings file that comes with a community board, and loads
// the board's layouts along with it. Link the `boardsettings` target.
#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "boardfile/board.h"
#include "boardfile/check.h"

namespace boardfile {

// Text by language: "en", "de", "fr", "it", "es" or "jp".
using LocalizedText = std::map<std::string, std::string>;

// The text for a language, or the English text if there is none.
const std::string& textFor(const LocalizedText& text, const std::string& language);

enum class Theme { Mario, DragonQuest };

struct TourMode {
    int bankruptcyLimit = 1; // bankrupt players needed to end the game
    std::optional<int> initialCash; // if set, replaces the normal starting cash
    std::array<std::string, 3> opponents;
    int clearRank = 1; // worst rank that still clears the board
};

struct Looping {
    LoopMode mode = LoopMode::None;
    double radius = 0;
    double horizontalPadding = 0;
    double verticalSquareCount = 0;
};

struct MusicTrack {
    std::string file;          // without ".brstm"
    std::optional<int> volume; // taken from the end of the name: "Song.50" is 50
};

struct Point {
    double x = 0;
    double y = 0;
};

// value * numerator / denominator + constant
struct PriceChange {
    int numerator = 1;
    int denominator = 1;
    int constant = 0;
    bool affectShopRank = false; // shop prices only
};

struct Mutators {
    std::optional<int> rollShopPriceMaxRoll; // roll a die to multiply shop prices
    std::optional<PriceChange> shopPrice;
    std::optional<PriceChange> stockPrice;
};

struct Author {
    std::string name;
    std::string url; // empty if not given, or if it was not a web address
};

struct Change {
    std::string version;
    std::vector<std::string> added, changed, removed;
};

struct BoardSettings {
    LocalizedText name;
    LocalizedText description;
    RuleSet rules = RuleSet::Standard;
    Theme theme = Theme::Mario;
    int initialCash = 0;
    int targetAmount = 0;
    int baseSalary = 0;
    int salaryIncrement = 0;
    int maxDiceRoll = 0;
    std::vector<std::string> layoutFiles; // without ".frb", in switch order
    std::vector<Point> switchRotationOrigins;
    std::optional<Looping> looping;
    TourMode tour;

    std::string background; // an original "bg..." name, or a custom file
    std::string mapIcon;    // empty if not given
    std::string bgmId;      // one of the game's own tracks; empty if not given
    // By use, such as "map" or "stock". With several tracks for one use, there
    // is one per layout. Uses with no custom music are left out.
    std::map<std::string, std::vector<MusicTrack>> music;
    std::vector<std::string> musicDownloads;

    // Which of the 128 venture cards are on. Empty means the rule set's default.
    std::optional<std::array<bool, 128>> ventureCards;
    std::map<std::string, std::vector<std::string>> districtNames; // by language
    std::map<std::string, std::map<int, std::string>> shopNames;   // by language, shop model
    Mutators mutators;

    std::vector<Author> authors;
    std::vector<Change> changelog;
    std::vector<std::string> tags;
    std::string notes; // Markdown
};

struct SettingsIssue {
    Severity severity;
    std::string field; // such as "tourMode.opponent1"; empty for the whole file
    std::string message;
};

struct SettingsResult {
    // Empty if the text is not valid YAML. Otherwise fields that had an Error
    // keep their default value, so an editor can still open the board.
    std::optional<BoardSettings> settings;
    std::vector<SettingsIssue> issues;
};

SettingsResult readSettings(const std::string& yaml);

// Leaves out comments and settings that the reader ignored.
std::string writeSettings(const BoardSettings& settings);

struct PackageResult {
    std::optional<BoardSettings> settings;
    std::vector<Board> layouts; // empty if any layout could not be read
    std::vector<SettingsIssue> issues;

    // Whether the board can be used. Run checkBoard on the layouts as well.
    bool ok() const;
};

// What the settings do to a match on these layouts, such as a target that is reached at once. Goes with checkBoard.
std::vector<Issue> checkSettings(const BoardSettings& settings, const std::vector<Board>& layouts);

// Loads a board from its .yaml file, or from the folder that holds it.
PackageResult loadPackage(const std::string& path);

// Saves a board as a .yaml file, with its layouts beside it, and makes the
// folder if needed. Money, dice and looping go from the settings into every
// layout. Layouts without names yet are named after the .yaml file.
// Returns an empty string on success, otherwise the error.
std::string savePackage(BoardSettings& settings, std::vector<Board>& layouts,
                        const std::string& path);

} // namespace boardfile
