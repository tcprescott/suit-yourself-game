// Where the match shows the players' names: in the list at the right, or in the bigger box with one player's money.
// For small signs of our own behind a name.
#pragma once

#include <optional>
#include <string>

struct CpuContext;

namespace FsPlayerList {

struct Name {
    float left, middle;    // of its first letter, in 480ths of the picture's height, from the upper left corner
    float widest;          // the room the game has for it; a longer name is made narrower
    float size;            // of the letters, sideways; they are stretched in a wide picture
};
// Of this player (0 to 3), or nothing while the name isn't on the screen. `width` is the picture's, in the same units.
std::optional<Name> NameOf(int player, float width);

// Puts a name, in UTF-8, into the list. The game does that only when a match begins, and a phone can take over later.
void Rename(CpuContext* ctx, int player, const std::string& name);

} // namespace FsPlayerList
