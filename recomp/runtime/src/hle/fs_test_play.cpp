// A match started for a test: on the board that is being edited, or wherever the test menu (fs_jump.cpp) goes.
//
// The board is lent to one match by a match setup, as a tournament's is, so it needs no place in the list of boards,
// and records and unlocks stay as they are. The players are made from nothing. What was chosen before in the menus
// comes back when the main menu or the title screen opens again, which is where a test match leads.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_test_play.h"

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

#include "boardfile/settings.h"
#include "fs_match_entry.h"
#include "fs_match_setup.h"
#include "fs_online_room.h"
#include "fs_party.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsTestPlay {
namespace {
constexpr uint32_t kProgress = 0x80817708u;              // Game::GameProgress, during a match
constexpr uint32_t kSequence = 0x80817DC4u, kScene = 0x2A8u;    // Game::GameSequenceManager
constexpr uint32_t kPlayMode = 0x80817EB0u;              // Game::GameSequenceDataAdapter; 1: with friends
constexpr uint32_t kRemotes = 0x8081CA80u - 0x4BD4u;     // the same adapter: who has a controller
constexpr uint32_t kSettingsSize = 0x250u;
constexpr uint32_t kTitle = 1, kOpening = 2, kBoardList = 7, kMainMenu = 12, kSaves = 13;

// Four different characters, by the game's numbers.
constexpr Players kPlayers{{{true, true, 0, 0}, {true, false, 1, 1}, {true, false, 2, 2}, {true, false, 3, 3}}};

enum class State { Off, Leaving, Playing, Over };
State g_state = State::Off;

struct Own {    // what the player had chosen in the menus
    std::vector<uint8_t> settings;
    uint32_t playMode;
    uint32_t scene;    // where the player was
};
std::optional<Own> g_own;
Players g_players;

uint32_t Scene() {
    const uint32_t sequence = Memory::Read32(kSequence);
    return sequence == 0 ? kOpening : Memory::Read32(sequence + kScene);
}

bool ReadFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    out.assign(std::istreambuf_iterator<char>(file), {});
    return !file.bad();
}

void PutBack() {
    FsMatchEntry::Cancel();
    FsMatchSetup::Clear();
    if (const uint32_t at = FsMatchEntry::Settings(); at != 0 && g_own) {
        std::memcpy(Memory::GetPointer(at, kSettingsSize), g_own->settings.data(), kSettingsSize);
        Memory::Write32(kPlayMode, g_own->playMode);
    }
    g_own.reset();
    g_state = State::Off;
}
} // namespace

std::string NotNow() {
    if (OnlineRoom::Where() != OnlineRoom::State::None) return "Leave the online room first.";
    if (Memory::Read32(kProgress) != 0) return "Leave the match that is being played first.";
    if (g_state == State::Leaving) return "The test match is about to start.";
    const uint32_t scene = Scene();
    if (FsMatchEntry::Settings() == 0 || scene == kOpening || scene == kSaves) return "Go to the game's main menu first.";
    return {};
}

std::string Start(const std::string& yaml) {
    if (std::string problem = NotNow(); !problem.empty()) return problem;

    const std::filesystem::path path = RuntimeConfigFile::PathFromUtf8(yaml);
    matchsetup::CustomBoard board;
    if (!ReadFile(path, board.settings)) return "The board could not be read.";
    const auto read = boardfile::readSettings(board.settings);
    if (!read.settings) return "The board could not be read.";
    for (const std::string& name : read.settings->layoutFiles) {
        std::string bytes;
        if (!matchsetup::isPlainName(name) || !ReadFile(path.parent_path() / RuntimeConfigFile::PathFromUtf8(name + ".frb"), bytes))
            return "The board's file \"" + name + ".frb\" could not be read.";
        board.layouts[name].assign(bytes.begin(), bytes.end());
    }

    const bool easy = read.settings->rules == boardfile::RuleSet::Easy;
    matchsetup::Setup setup = FsMatchSetup::Fresh(easy ? matchsetup::Rules::Easy : matchsetup::Rules::Standard, 0);
    setup.name = "Test play";
    setup.target = read.settings->targetAmount;
    setup.turnOrder = matchsetup::TurnOrder::AsPicked;    // player 1 begins
    setup.customBoard = std::move(board);
    return Start(setup, kPlayers);
}

std::string Start(const matchsetup::Setup& setup, const Players& players) {
    if (std::string problem = NotNow(); !problem.empty()) return problem;
    PutBack();    // of an earlier test, whose results are still open
    const uint8_t* bytes = Memory::GetPointer(FsMatchEntry::Settings(), kSettingsSize);
    Own own{{bytes, bytes + kSettingsSize}, Memory::Read32(kPlayMode), Scene()};
    if (std::string problem = FsMatchSetup::Use(setup, FsMatchSetup::From::NextMatch); !problem.empty()) return problem;
    g_own = std::move(own);
    g_players = players;
    g_state = State::Leaving;
    FsMatchEntry::Request();
    return {};
}

bool Playing() { return g_state == State::Playing || g_state == State::Over; }

void MatchStarting(CpuContext* ctx) {
    if (g_state != State::Leaving) return;
    if (FsMatchSetup::Current() == nullptr) {    // a replay took its place
        PutBack();
        return;
    }
    g_state = State::Playing;
    FsMatchEntry::Fill(ctx, g_players);
    // The menu of a match with friends has "Quit" where the other has "Quick save", which would take the place of the
    // player's own saved match.
    Memory::Write32(kPlayMode, 1);
    // With phones each place plays for itself: the phone of player 1 for the first player, and so on.
    if (FsParty::On()) {
        for (uint32_t i = 0; i < kPlayers.size(); ++i) Memory::Write32(FsMatchEntry::Settings() + 4 + i * 0x84 + 0x60, i);
        Memory::Write32(kRemotes, 1);    // one each
    }
    RT_LOG(RT_TAG_RUNTIME) << "Test play" << std::endl;
}

void MatchEnding() {
    if (g_state == State::Playing) g_state = State::Over;    // the results still need the settings
}

uint32_t MenuOpens(uint32_t scene) {
    if (g_state != State::Over) return scene;
    // After the results the game goes on with the choice of a board, for players who came through Free Play. These
    // didn't, so they go back to where they can choose anything.
    if (scene == kBoardList) scene = g_own && g_own->scene == kTitle ? kTitle : kMainMenu;
    if (scene == kMainMenu || scene == kTitle) PutBack();
    return scene;
}

} // namespace FsTestPlay
