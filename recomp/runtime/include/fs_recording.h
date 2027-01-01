// Reads a match log for a replay. This file knows nothing of the game, so that it can be tested without it.
// See recomp/docs/match-log.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fs_audience_vote.h"
#include "fs_shared_log.h"

namespace Replay {

constexpr uint32_t kDecisionSize = 0x18u;           // Game::ST_PROGRESS_STREAM_DATA
constexpr uint32_t kMatchSettingsSize = 0x250u;

struct Recorded {
    uint32_t frame;
    uint8_t data[kDecisionSize];
    uint32_t random[4];
};
struct Recording {
    uint32_t seed[4];
    std::vector<uint8_t> settings;
    std::string setup;              // the match setup it was played by, or nothing
    std::vector<Recorded> decisions;
    int tradeOffers = 0;                                  // to the same player per turn; older logs had no limit
    std::vector<std::pair<std::size_t, int>> conceded;    // after how many decisions, and who
    std::vector<uint32_t> arcades;                        // the seed of each arcade game; older logs have none
    std::vector<std::pair<uint32_t, FsAudience::Votes>> audience;    // by the number of the question
    std::optional<SharedLog::Recorded> shared;            // what all players drew together, in an online match
};

inline int Mode(const Recorded& decision) { return decision.data[0] << 8 | decision.data[1]; }

// Why a log can't be played again, by its first line, or nothing.
std::string WhyNot(const std::string& firstLine);
// Reads the log's .jsonl. Returns what is wrong with it, or nothing.
std::string Read(std::istream& file, Recording& out);
std::string Read(const std::filesystem::path& path, Recording& out);

} // namespace Replay
