// The words of a problem report: takes private details out of logs, and puts the parts together. It knows nothing of
// the game, so recomp/tests/unit/report_text.cpp can try it alone. fs_report.h collects the parts.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ReportText {

// Takes words and folders out of a text, and whatever looks like an e-mail address, a network address, a password or
// the folder of a user. What is hidden is replaced, so that a reader sees that something was there.
class Cleaner {
public:
    // A name or a code, wherever it stands as a word of its own. Capital letters don't matter.
    void word(const std::string& text, const std::string& instead);
    // A folder, written with any kind of slash.
    void folder(const std::string& path, const std::string& instead);
    std::string clean(std::string_view text) const;
    // For a line of JSON: leaves its keys alone, and values that are nothing but the word.
    std::string cleanJson(std::string_view line) const;

private:
    struct Rule {
        std::string text, instead;
        bool path;
    };
    std::vector<Rule> rules_;                           // longest first
    std::array<std::vector<std::size_t>, 256> first_;    // by their first character
    void add(Rule rule);
    std::string words(std::string_view text, bool json) const;
};

// Names that the game itself gives to players. They say nothing about anybody.
bool IsGameName(std::string_view name);

// console.log: also leaves out lines that may hold private things in a form that no cleaner finds.
std::string Console(std::string_view log, const Cleaner& cleaner);
// Config.toml: numbers and switches as they are, texts only where they can't be private.
std::string Settings(std::string_view toml);
// A match log for reading and the one for playing again, with "Player 1" to "Player 4" for the names of people.
// `lines` holds the names, so without it nothing is returned.
struct Match {
    std::string text, lines;
};
Match CleanMatch(std::string_view text, std::string_view lines, Cleaner cleaner);

// What the log says about the computer.
std::string Computer(std::string_view log);
// The match log that the last "Match log:" line names, without its folder and without ".txt".
std::string MatchLogName(std::string_view log);
// Whether that run of the game got as far as its first picture.
bool GotGoing(std::string_view log);
// The beginning and the end of a long text, in whole lines, and in between how much is missing.
std::string Shorten(std::string_view text, std::size_t beginning, std::size_t end);

struct Run {
    std::filesystem::path folder;
    long long started = 0;      // seconds since 1970
    bool crashed = false;       // or frozen until somebody closed it
    bool frozen = false;        // and didn't crash
    bool own = false;           // has the number of this process
    bool offered = false;       // the player was asked about this crash
};
// The folders in Logs, newest first, without that of this process.
std::vector<Run> Runs(const std::filesystem::path& logs, unsigned long self);

struct Section {
    std::string title, text;
};
std::string Compose(const std::string& build, const std::string& made, const std::string& description, const std::vector<Section>& sections);

// A text as JSON, with its quotation marks. What isn't UTF-8 becomes a question mark.
std::string JsonText(std::string_view text);
// The number that the inbox gave a report, from its answer. Nothing if it isn't one.
std::string ReportNumber(std::string_view answer);

} // namespace ReportText
