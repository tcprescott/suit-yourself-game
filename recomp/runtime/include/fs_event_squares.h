// Playing a venture card outside the venture square.
#pragma once

#include <cstdint>

namespace FsEventSquares {
// Chooses the card, 1 to 128, that is played the next time that the match goes to the venture card step (mode 0x1F).
// 0 takes the choice back. Without one, the step lets the player pick from the grid as usual.
void PlayCard(uint32_t card);
} // namespace FsEventSquares
