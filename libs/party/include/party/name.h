// The names players may type. They come from strangers' devices, so the game checks them itself.
#pragma once

#include <cstddef>
#include <string>

namespace party {

constexpr std::size_t kMostLetters = 10;    // as long as a Mii's name; the game has room for 17

enum class NameProblem { None, Empty, Long, Letter };

struct Name {
    NameProblem problem = NameProblem::None;
    std::u16string text;    // what the game shows; empty if there is a problem
};

// Takes UTF-8. Removes spaces around the name and double spaces in it. Letters are allowed if every font of the game that
// shows names has them: English and most West European ones. Not allowed, although the fonts have them: < > { } \ % and
// the like, which mean something in the game's texts.
Name checkName(const std::string& utf8);

// Whether two names look the same: capitals don't count.
bool sameName(const std::u16string& a, const std::u16string& b);

} // namespace party
