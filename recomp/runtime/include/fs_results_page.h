// The "Dice rolls" page of the results screen.
#pragma once

#include <cstdint>
#include <string>

namespace FsResultsPage {
// A message of ours by its number, or nullptr.
const std::string* FindText(uint32_t message);
// The game's arrows to other pages (Game::ResultArrowUI) while the player looks through the results, or 0.
uint32_t Arrows();
} // namespace FsResultsPage
