// Checks the files that a community board brings along: music (.brstm) and a background (.cmpres with its .scene).
// The game trusts such files and stops when one is damaged, so look at a stranger's file here first.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace boardfile {

// Why the game can't play this music file, or an empty text if it can. `start` holds the first bytes of the file: 64 KB
// are enough, or all of a smaller one.
std::string checkMusic(const std::vector<std::uint8_t>& start, std::uint64_t fileSize);

// Undoes the compression of a .cmpres file (Nintendo's LZ77, types 0x10 and 0x11). Data that is not compressed is
// given back as it is; damaged data, or more than `limit` bytes of it, as nothing.
std::vector<std::uint8_t> unpack(const std::vector<std::uint8_t>& data, std::size_t limit);

// Why the game can't show this background, or an empty text if it can: the .scene file names models and animations,
// and the game stops if one of the models is not in the .cmpres file.
std::string checkBackground(const std::vector<std::uint8_t>& cmpres, const std::string& scene);

// Whether a background holds this model, such as the lift that some squares need.
bool hasModel(const std::vector<std::uint8_t>& cmpres, const std::string& model);

} // namespace boardfile
