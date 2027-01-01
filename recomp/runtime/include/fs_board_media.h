// A custom board's own music and background. See fs_board_media.cpp; custom_boards.cpp asks it what to use.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace CustomBoards {
struct Playing;
}

namespace BoardMedia {

// Looks at the files of the board whose match is starting. nullptr for an original board.
void MatchStarting(const CustomBoards::Playing* board);

// The sound number of the board's own music for the layout in play, or 0 if it has none.
uint32_t MapMusic();

// The name that the game can load the board's own background by, or an empty text if it has none that works.
const std::string& Background();

// Whether the board's own background holds this model. Nothing if it has no background that works.
std::optional<bool> OwnBackgroundHas(const std::filesystem::path& folder, const std::string& background,
                                     const std::string& model);

// ---- For the disc ----
// Like CustomBoards::DiscFiles, but each file has room for `room` bytes. The game sees how large it is at the time.
struct DiscFile {
    std::string path;
    uint32_t room;
};
std::vector<DiscFile> DiscFiles();
// Copies a part of such a file. False if the path is not one of them. What lies past its end reads as 0.
bool ReadDiscFile(const std::string& dvdPath, uint32_t offset, uint32_t length, std::vector<uint8_t>& out);

} // namespace BoardMedia

// In dvd.cpp: changes how large the game finds a file on the disc, within the room that it was given.
void DvdSetFileSize(const std::string& dvdPath, uint32_t size);
