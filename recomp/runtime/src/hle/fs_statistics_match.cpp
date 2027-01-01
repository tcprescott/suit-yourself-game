// Which matches count follows the game's own records: those that are played to the end, for the player whose save is
// open. Replays, test matches and matches that are only watched don't.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_statistics_match.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "boardfile/settings.h"
#include "custom_boards.h"
#include "fs_dice.h"
#include "fs_guest.h"
#include "fs_match_log.h"
#include "fs_online_watch.h"
#include "fs_replay.h"
#include "fs_test_play.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsStatistics {
namespace MatchFile {    // named, because the runtime's files are compiled together

// Game::GameResultScene
constexpr uint32_t kPlaces = 0x210, kOwner = 0x320;    // the players from first to last, and the one whose save is open or -1
// Gm::Board and Gm::Player
constexpr uint32_t kMap = FsGuest::kBoard + 0x53F0, kTurnCount = FsGuest::kBoard + 0x53FC, kTarget = FsGuest::kBoard + 0x540C, kLargestRoll = FsGuest::kBoard + 0x5424;
constexpr uint32_t kActive = 0x470, kNetWorth = 0x4B0;
// Flag::Volatile's block, with a Game::_PLAYERINFO for each player
constexpr uint32_t kSettings = 0x8081727C, kPlayerInfo = 0x214 + 4, kPlayerInfoSize = 0x84, kCharacter = 0x40, kComputer = 0x58;
// Flag::SaveData: the number of the save that is open, and each save with the date it was begun on
constexpr uint32_t kSaveData = 0x804AC788, kCurrentSave = 4, kSaves = 0x20, kSaveSize = 0xE780, kBegun = 0x410, kSaveCount = 10;

int Read(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }
std::filesystem::path File() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "finished-matches.txt"; }

// Tells a save from the others, and from one that was deleted to make room for it. Empty without one.
std::string ThisSave() {
    const uint32_t save = Memory::Read32(kSaveData + kCurrentSave);
    if (save >= kSaveCount) return {};
    const uint32_t begun = kSaveData + kSaves + save * kSaveSize + kBegun;
    char text[32];
    std::snprintf(text, sizeof text, "%u/%08x%08x", save + 1, Memory::Read32(begun), Memory::Read32(begun + 4));
    return text;
}

Player Look(int number) {
    const auto at = static_cast<uint32_t>(number);
    const uint32_t settings = Memory::Read32(kSettings), info = settings + kPlayerInfo + at * kPlayerInfoSize;
    Player player;
    player.name = MatchLog::PlayerName(number);
    if (settings != 0 && Memory::Read32(info + kComputer) != 0) player.character = Memory::Read8(info + kCharacter);
    player.worth = Read(FsGuest::kPlayers + at * FsGuest::kPlayerSize + kNetWorth);
    return player;
}

Match Look(uint32_t scene, int owner) {
    Match match;
    match.time = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    match.seconds = FsDice::Seconds();
    // A custom board's number depends on which others are there, so its name says which it is.
    const auto* custom = CustomBoards::Current();
    match.board = custom != nullptr ? "custom/" + boardfile::textFor(custom->settings.name, "en") : std::to_string(Read(kMap));
    match.boardName = MatchLog::BoardName();
    match.easy = Read(FsGuest::kEasyRule) != 0;
    match.target = Read(kTarget);
    match.save = ThisSave();
    match.die = std::clamp(Read(kLargestRoll), 1, 99);
    match.allRolls = FsDice::Complete();
    match.own = -1;
    std::vector<int> numbers;
    for (uint32_t place = 0; place < 4; ++place) {
        const int number = Read(scene + kPlaces + place * 4);
        if (number < 0 || number > 3 || Memory::Read8(FsGuest::kPlayers + static_cast<uint32_t>(number) * FsGuest::kPlayerSize + kActive) == 0) continue;
        if (number == owner) match.own = static_cast<int>(numbers.size());
        numbers.push_back(number);
        match.players.push_back(Look(number));
    }
    for (const FsDice::Roll& roll : FsDice::Rolls()) {
        const auto found = std::ranges::find(numbers, roll.player);
        if (roll.kind != FsDice::Roll::Free || roll.value < 1 || roll.value > match.die || found == numbers.end()) continue;
        std::vector<int>& rolls = match.players[static_cast<std::size_t>(found - numbers.begin())].rolls;
        rolls.resize(static_cast<std::size_t>(match.die));
        ++rolls[static_cast<std::size_t>(roll.value) - 1];
    }
    if (!numbers.empty()) match.rounds = Read(kTurnCount) / static_cast<int>(numbers.size()) + 1;    // it counts each player's turn
    return match;
}
} // namespace MatchFile
using namespace MatchFile;

void Finished(uint32_t scene) {
    const int owner = Read(scene + kOwner);
    if (owner < 0 || owner > 3 || ThisSave().empty() || Replay::IsReplay() || FsTestPlay::Playing() || OnlineWatch::Active()) return;
    const Match match = Look(scene, owner);
    if (match.own < 0) return;
    // If the last line was cut off, as when the computer went out, this one still begins on its own.
    bool begins = true;
    if (std::ifstream before(File(), std::ios::binary | std::ios::ate); before && before.tellg() > 0) {
        before.seekg(-1, std::ios::end);
        begins = before.get() == '\n';
    }
    std::ofstream file(File(), std::ios::binary | std::ios::app);
    file << (begins ? "" : "\n") << Write(match) << '\n';
    file.flush();
    if (!file) RT_LOG(RT_TAG_RUNTIME) << "the match could not be added to finished-matches.txt" << std::endl;
}

std::vector<Match> OfThisSave() {
    std::vector<Match> matches;
    const std::string save = ThisSave();
    if (save.empty()) return matches;
    std::ifstream file(File(), std::ios::binary);
    for (std::string line; std::getline(file, line);)
        if (auto match = FsStatistics::Read(line); match && match->save == save) matches.push_back(std::move(*match));
    return matches;
}

} // namespace FsStatistics
