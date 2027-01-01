// Venture cards that mods made with game.card.
#pragma once

#include <cstdint>
#include <string>

struct CpuContext;

namespace FsModCards {

// A mod's words for this card, made safe for the game to draw. Empty if it is the game's own card, and outside a match.
std::string Text(std::uint32_t card);
// Whether a mod may play this card now. The game's cards that need districts can stop a match with Easy Rules, which have
// none, so the original's deck for those rules leaves them out. A mod's own card under such a number is fine.
bool Works(int card);
// Does what the mod's card does, if the card that was shown last is one. Otherwise returns false, and the game's own
// effect is due.
bool Play(CpuContext* ctx, std::uint32_t card, int player);

// Adds to a player's cash in the match, and so to their net worth.
void AddCash(int player, std::int32_t amount);
// Has the players' panels follow, if cash was moved since. The end of a turn does it by itself.
void ShowCash(CpuContext* ctx);

} // namespace FsModCards
