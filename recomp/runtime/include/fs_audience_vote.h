// A question to the audience as the match keeps it, and how the votes are counted. This file knows nothing of the game, so
// that it can be tested without it: recomp/tests/unit/audience_vote.cpp. See fs_audience.h.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "scripting/host.h"

namespace FsAudience {

using Votes = std::array<uint16_t, scripting::kMostChoices>;    // for each choice

struct Kept {
    uint32_t number = 0;     // the questions of a match are counted from 1
    int32_t closes = 0;      // the turn that ends the vote as it begins
    bool due = false;        // it has begun, and the mods haven't heard the result yet
    scripting::Question question;
};
// As numbers, for the memory that mods have in a match.
std::vector<uint32_t> Pack(const Kept& kept);
// Nothing when it can't be right: in an online match these come from the host.
std::optional<Kept> Unpack(const std::vector<uint32_t>& words);

// Which choice has won, from 0. Only those count that are still possible. `chance` decides between choices with as many votes,
// and when there are none at all.
std::size_t Winner(const Votes& votes, const std::vector<bool>& possible, uint64_t chance);

// A result in the match log is an event "audience" with the number of the "question" and these. Reads such a line.
inline constexpr std::array<const char*, scripting::kMostChoices> kVotesFor{"votes_1", "votes_2", "votes_3", "votes_4"};
std::optional<std::pair<uint32_t, Votes>> FromLog(const std::string& line);

} // namespace FsAudience
