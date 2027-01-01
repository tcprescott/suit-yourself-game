// The mods that come with Suit Yourself: what the menus say about each. The scripts are in libs/scripting/builtin.
#pragma once

#include <string>
#include <vector>

namespace FsMods {
// In the Mods panel each group has a tab.
enum class ModGroup { Rules, Computers, Looks };
struct InWords {
    const char *english, *french, *spanish;
};
struct BuiltInMod {
    std::string name;       // as in the list, in the log, and in Config.toml. Never change one: players would lose their choice
    std::string source;
    const char *french, *spanish;                       // the name
    const char *about, *aboutFrench, *aboutSpanish;     // one line
    ModGroup group = ModGroup::Rules;
    InWords original{}, changed{};                      // what the original does, and what the game does with the mod
};
const std::vector<BuiltInMod>& BuiltInMods();
} // namespace FsMods
