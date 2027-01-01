// The mods that come with the game: the scripts in the folder "builtin".
#pragma once

#include <string>
#include <vector>

namespace scripting {
struct BuiltIn {
    std::string id;      // the name of its file, without the ending
    std::string source;
};
const std::vector<BuiltIn>& builtIn();
}  // namespace scripting
