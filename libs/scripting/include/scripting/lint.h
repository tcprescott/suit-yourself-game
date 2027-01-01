// Reads a script without running it, and says what is probably wrong: things that Luau accepts, but that don't do what
// their writer means. What certainly fails shows when the script is tried, with Host.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace scripting {

struct Finding {
    int line = 0;       // from 1, or 0 if it is about the whole script
    bool error = false; // the mod would be refused or switched off. Otherwise a hint, which can be wrong
    std::string words;
};

// What the app offers to scripts.
struct Offer {
    struct Event {
        std::string name;
        std::vector<std::string> arguments; // their names in order. "player" and "square" are such objects
        bool answers = true;                // whether what a handler returns counts
        bool remembers = false;             // whether it may change memory
        bool inMatch = true;                // whether it is part of a match, so that online every PC must agree
    };
    std::vector<Event> events;
    std::vector<std::string> playerFields, squareFields, matchFields, squareTypes;
};

struct Lint {
    std::vector<Finding> findings;       // by line. Mistakes in the syntax come alone
    std::map<std::string, int> handlers; // by event, the line of its first game.on
    bool empty = false;                  // nothing but comments
};

Lint lint(const std::string& source, const Offer& offer);

// The name that was probably meant, or nothing.
std::string closest(const std::string& name, const std::vector<std::string>& names);

} // namespace scripting
