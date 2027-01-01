// Reading and writing .frb files. Nothing here throws on bad input.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "boardfile/board.h"

namespace boardfile {

struct ReadResult {
    std::optional<Board> board; // empty if the file could not be read
    std::string error;          // why, when `board` is empty
    // Problems that were repaired while reading, such as a wrong size field.
    std::vector<std::string> notes;
};

struct WriteResult {
    std::vector<std::uint8_t> bytes; // empty on failure
    std::string error;               // empty on success
    bool ok() const { return error.empty(); }
};

ReadResult readBoard(const std::uint8_t* data, std::size_t size);
ReadResult readBoard(const std::vector<std::uint8_t>& data);
WriteResult writeBoard(const Board& board);

ReadResult readBoardFile(const std::string& path);
// Writes to a temporary file first, so a failed save leaves the old file alone.
// Returns an empty string on success, otherwise the error.
std::string writeBoardFile(const Board& board, const std::string& path);

// Size of the part of the file that the game loads into memory.
constexpr std::size_t gameDataSize(std::size_t squareCount) { return 0x40 + 0x20 * squareCount; }

} // namespace boardfile
