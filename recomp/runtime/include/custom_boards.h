// Custom boards: every folder in `boards`, beside Config.toml, that holds a board's .yaml and .frb files. The
// boards appear in the Free Play list after the original ones. See custom_boards.cpp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "boardfile/check.h"
#include "boardfile/settings.h"

struct CpuContext;

namespace CustomBoards {

// What a board may have to be played.
boardfile::Limits GameLimits();

// The folder that holds one folder per board.
std::filesystem::path Folder();

// Looks at the folder again. The game does this by itself whenever it builds its list of boards, and reads the
// board's files again when a match starts, so this is only needed to update the list in the "Boards" window.
void Rescan();

// Why the board in this folder can't be played, as of the last look; empty if it can.
std::string Problem(const std::filesystem::path& folder);

// ---- A board for one match, such as a tournament's or the one that the host of an online match chose ----
// Lets a match be played on the board in any folder, without putting it in the list. It is checked as the player's own
// boards are, and nothing is written to their folder, records or unlocks. Returns why it can't be played by these
// rules, or nothing and its map number. There is one at a time: the next one takes its place and its number.
// The folder may only hold what FilesOf gives, and only the game should be able to write there: it is read again when
// the match starts. Music and a background come from the player's own copy of the same board, or else from an original
// board. Call it on the game's thread, and not during a match on such a board.
std::string Lend(const std::filesystem::path& folder, bool easy, uint32_t* map);
// Takes it back. Does nothing if no board is lent.
void TakeBack();

struct BoardFile {
    std::filesystem::path path;
    uint64_t size;
};
// The files of a custom board to send to others: its settings and layouts. Empty for an original board.
std::vector<BoardFile> FilesOf(uint32_t map);

// The boards that can be played now, as in the Free Play list.
struct Listed {
    boardfile::BoardSettings settings;
    std::vector<boardfile::Board> layouts;
};
std::vector<Listed> List();
// The same boards by their map numbers, which stay the same until the game closes, in the order of the list.
struct Choice {
    uint32_t map;
    std::string name;    // in the game's language
    bool easy;           // made for the Easy Rules; the list shows only those for the rules in use
};
std::vector<Choice> Choices();
// The number of the board in this folder, or 0 when it can't be played or isn't there, as of the last look.
uint32_t MapIn(const std::filesystem::path& folder);
// The board with this number, as of the last look. Nothing for the original ones.
std::optional<Listed> Look(uint32_t map);
// For going to Free Play right after: its list has this board chosen when it opens, and the game is set to the rules that
// the board is made for. The main menu gives the player's own rules back.
void ChooseNext(uint32_t map);
void MenuOpens(uint32_t scene);    // from fs_game_menu.cpp, before the game makes this screen

// The custom board of the match being played, as its files were when the match started.
struct Playing {
    std::filesystem::path folder;    // where its music and background are
    boardfile::BoardSettings settings;
    std::vector<boardfile::Board> layouts;
};
// nullptr on an original board. The pointer is good until the next match starts.
const Playing* Current();

// Whether a map number of the game means a custom board.
bool IsCustom(uint32_t map);

// Whether it means the last place in the Free Play list, "Get more boards", which is not a board.
bool IsDownloadEntry(uint32_t map);

// The original board that a custom board borrows from where it has nothing of its own, such as district names. Any
// other map number is given back as it is.
uint32_t StandIn(uint32_t map);

// Puts a short text where the game can read it, and gives its address. It is good for a few screens or files.
uint32_t PutText(const std::string& text);

// ---- For fs_match_log.cpp, which has the wrappers ----
void MatchStarting(CpuContext* ctx);                 // before the match is made
void GameLoaded(CpuContext* ctx, uint32_t board);    // after the Gm::Board at this address got a saved match

// ---- For the disc ----
// The game loads boards as files, and the list of files on the disc is fixed when the game starts. So the disc gets
// a few extra files of a fixed size, and a board is put in one of them when the game asks for its name.
constexpr uint32_t kDiscFileSize = 0x1040;    // the game's data of a board with 128 squares
std::vector<std::string> DiscFiles();
// What such a file holds now (kDiscFileSize bytes), or nullptr if the path is not one of them.
const uint8_t* DiscFile(const std::string& dvdPath);

// The "Boards" window, opened from the menu bar (F10).
void DrawSettings();

} // namespace CustomBoards
