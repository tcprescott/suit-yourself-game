// Checks a mod without a match: reads the script, loads it as the game would, and asks it everything the game asks with a
// made-up match. For the mod editor, and for tools/modcheck, which is built without the game.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "scripting/lint.h"

namespace ModCheck {

// What scripts can use, as fs_mods.cpp has it.
const scripting::Offer& Offered();

struct Report {
    std::vector<scripting::Finding> findings;  // errors and hints, by line
    std::vector<std::string> handled;          // the events it has handlers for, and "card 5" for a card it made
    // By event: how many answers it changed in the made-up match, and the first of them in words.
    std::vector<std::pair<std::string, std::pair<int, std::string>>> changes;
    std::vector<std::string> printed;          // the first few lines
    bool good() const;                         // no errors
};

// One check, in small pieces, so that a screen can stay smooth meanwhile.
class Check {
public:
    Check(std::string name, std::string source);
    ~Check();
    // Goes on for about this long, and returns whether it is done. One question to a script can take longer than that,
    // but at most kSlow, and a check with many slow answers ends early.
    bool step(double milliseconds);
    const Report& report() const;

    static constexpr double kSlow = 60;        // milliseconds

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

// Events of kModEvents that the check doesn't know how to ask. Should be none.
std::vector<std::string> Unknown();

} // namespace ModCheck
