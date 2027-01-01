// What the Mods panel shows about a player's own mod: the comment at the top of its script.
#include "fs_mod_about.h"

#include <cstdio>

namespace {
int g_failed = 0;
void Same(const std::string& source, const std::string& wanted) {
    if (const std::string got = FsMods::AboutIn(source); got != wanted) {
        std::printf("\"%s\" gave \"%s\", not \"%s\"\n", source.c_str(), got.c_str(), wanted.c_str());
        ++g_failed;
    }
}
} // namespace

int main() {
    Same("", "");
    Same("-- Doubles salaries.\ngame.on()", "Doubles salaries.");
    Same("\xEF\xBB\xBF--!strict\r\n\r\n-- One,\r\n-- two.\r\n\r\n-- Not this.\r\n", "One, two.");
    Same("----------\n-- Title --\n----------\nlocal a", "Title");
    Same("local a = 1 -- no\n-- nor this", "");
    Same("--[[ a block ]]", "");
    Same("--", "");
    Same("-- cut off", "cut off");
    // Never more than 400 bytes, and never half a letter.
    std::string accents;
    for (int i = 0; i < 300; ++i) accents += "\xC3\xA9";
    if (const auto about = FsMods::AboutIn("-- a" + accents); about.size() != 399) {
        std::printf("a long one has %zu bytes\n", about.size());
        ++g_failed;
    }
    return g_failed == 0 ? 0 : 1;
}
