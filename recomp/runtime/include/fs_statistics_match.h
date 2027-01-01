// Notes each finished match in a file beside Config.toml, for the "More records" pages (fs_statistics.h). Everything
// here runs on the game's thread.
#pragma once

#include <cstdint>
#include <vector>

#include "fs_statistics.h"

namespace FsStatistics {

// The results have begun: `scene` is Game::GameResultScene, after the game has added the match to its own records.
void Finished(uint32_t scene);
// The matches of the player whose save is open, the oldest first. Reads the file.
std::vector<Match> OfThisSave();

} // namespace FsStatistics
