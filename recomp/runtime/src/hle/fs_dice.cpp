// Keeps every roll of the match. The game itself forgets a roll as soon as the player has moved.
//
// The rolls are also written to a file after each one and at a quick save, because a match can be suspended and resumed another day.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_dice.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include "fs_guest.h"
#include "fs_match_log.h"
#include "fs_mods.h"
#include "fs_replay.h"
#include "memory.h"
#include "runtime_config.h"

namespace FsDice {
namespace {

using FsGuest::kBoard;
constexpr uint32_t kMap = kBoard + 0x53F0u, kTurnCount = kBoard + 0x53FCu, kStartCash = kBoard + 0x5408u, kTarget = kBoard + 0x540Cu,
                   kLargestRoll = kBoard + 0x5424u;
constexpr uint32_t kNextRoll = 0x458u, kActive = 0x470u, kNetWorth = 0x4B0u;    // in a player
constexpr uint32_t kRanking = kBoard + 0x571Cu;       // the players from first to last; Gm::Board::CalcRanking
constexpr uint32_t kPrizeRoll = 0x22814u;             // in Game::GameProgress

std::vector<Roll> g_rolls;
bool g_complete = true;
int g_player = 0;    // who rolls
int g_secondsBefore = 0;    // played before the match was suspended, or -1 when that isn't known
std::chrono::steady_clock::time_point g_since;

int Read(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }
uint32_t PlayerAt(int player) { return FsGuest::kPlayers + static_cast<uint32_t>(player) * FsGuest::kPlayerSize; }

std::filesystem::path File() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "dice-of-last-match.txt"; }

// What tells one match from another, as far as a suspended match still knows it.
std::string MatchName() {
    std::string name = std::to_string(Read(kMap)) + ' ' + std::to_string(Read(kTarget)) + ' ' + std::to_string(Read(kStartCash)) + ' ' +
                       std::to_string(Read(kLargestRoll));
    for (int i = 0; i < 4; ++i) name += '\t' + MatchLog::PlayerName(i);
    std::ranges::replace(name, '\n', ' ');
    return name;
}

void Save() {
    if (Replay::IsReplay()) return;    // the file may belong to the player's quick save
    std::ofstream file(File(), std::ios::binary | std::ios::trunc);
    file << MatchName() << '\n' << (g_complete ? "complete" : "resumed");
    if (const int seconds = Seconds(); seconds >= 0) file << ' ' << seconds;
    file << '\n';
    for (const Roll& roll : g_rolls) file << roll.turn << ' ' << roll.player << ' ' << roll.value << ' ' << static_cast<int>(roll.kind) << '\n';
}

bool Load() {
    std::ifstream file(File(), std::ios::binary);
    std::string name, state;
    if (!std::getline(file, name) || !std::getline(file, state) || name != MatchName()) return false;
    g_rolls.clear();
    std::istringstream words(state);    // the time was added later
    std::string word;
    int seconds = -1;
    words >> word;
    if (!(words >> seconds)) seconds = -1;
    g_complete = word == "complete";
    Roll roll;
    for (int kind = 0; file >> roll.turn >> roll.player >> roll.value >> kind;) {
        if (roll.player < 0 || roll.player > 3 || kind < Roll::Free || kind > Roll::Prize) break;
        roll.kind = static_cast<Roll::Kind>(kind);
        g_rolls.push_back(roll);
    }
    if (!g_rolls.empty() && g_rolls.back().turn >= Read(kTurnCount) - 4) {    // each player's turn counts
        g_secondsBefore = seconds;
        return true;
    }
    g_rolls.clear();    // it is from another match with the same players
    return false;
}

std::string Thousands(int number) {
    std::string text = std::to_string(number);
    for (int at = static_cast<int>(text.size()) - 3; at > (number < 0 ? 1 : 0); at -= 3) text.insert(static_cast<size_t>(at), ",");
    return text;
}

} // namespace

const std::vector<Roll>& Rolls() { return g_rolls; }
bool Complete() { return g_complete; }
int Seconds() {
    if (g_secondsBefore < 0) return -1;
    return g_secondsBefore + static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - g_since).count());
}

void MatchStarting() {
    g_rolls.clear();
    g_complete = true;
    g_secondsBefore = 0;
    g_since = std::chrono::steady_clock::now();
}

Roll::Kind BeforeRoll(uint32_t progress) {
    g_player = Read(FsGuest::kCurrentPlayer);
    if (Read(progress + kPrizeRoll) != 0) return Roll::Prize;
    // What a card says of the next roll: 1, 7, or 7 or 8.
    const int next = g_player >= 0 && g_player < 4 ? Read(PlayerAt(g_player) + kNextRoll) : 0;
    return next == 1 || next == 7 || next == 15 ? Roll::Fixed : Roll::Free;
}

void Rolled(Roll::Kind kind, int value) {
    if (g_player < 0 || g_player > 3) return;    // a guest, such as a slime
    g_rolls.push_back({Read(kTurnCount), g_player, value, kind});
    Save();
}

void Suspended() {
    if (!g_rolls.empty()) Save();    // without a roll there is nothing to go on with, and the file may be another match's
}

void Restored() {
    const int turn = Read(kTurnCount), player = Read(FsGuest::kCurrentPlayer);
    if (g_rolls.empty() && turn > 0 && !Load()) {
        g_complete = false;
        g_secondsBefore = -1;
    }
    // The turn that begins now, and all after it, will be played again.
    const auto again = std::ranges::find_if(g_rolls, [&](const Roll& roll) { return roll.turn > turn || (roll.turn == turn && roll.player == player); });
    g_rolls.erase(again, g_rolls.end());
}

void Finished() {
    if (Replay::IsReplay()) return;
    std::error_code error;
    std::filesystem::remove(File(), error);
}

std::string Report() {
    static constexpr std::array<const char*, 4> kPlaces = {"1st", "2nd", "3rd", "4th"};
    std::string text = "Fortune Street results\n" + MatchLog::BoardName() + ", " + (Read(FsGuest::kEasyRule) != 0 ? "Easy Rules" : "Standard Rules") +
                       ", target " + Thousands(Read(kTarget)) + "\n\n";
    std::vector<int> players;
    for (uint32_t place = 0; place < 4; ++place) {
        const int player = Read(kRanking + place * 4);
        if (player < 0 || player > 3 || Memory::Read8(PlayerAt(player) + kActive) == 0) continue;
        text += std::string(kPlaces[players.size()]) + "  " + MatchLog::PlayerName(player) + "  " + Thousands(Read(PlayerAt(player) + kNetWorth)) + '\n';
        players.push_back(player);
    }
    text += "\nDice rolls, in order\n";
    bool fixed = false, prize = false;
    for (const int player : players) {
        text += MatchLog::PlayerName(player) + ':';
        int count = 0, sum = 0;
        for (const Roll& roll : g_rolls) {
            if (roll.player != player) continue;
            const std::string value = std::to_string(roll.value);
            text += roll.kind == Roll::Prize ? " (" + value + ")" : roll.kind == Roll::Fixed ? " " + value + "*" : " " + value;
            fixed |= roll.kind == Roll::Fixed;
            prize |= roll.kind == Roll::Prize;
            if (roll.kind != Roll::Free) continue;
            ++count;
            sum += roll.value;
        }
        if (count > 0) {
            std::array<char, 32> average{};
            std::snprintf(average.data(), average.size(), "%.1f", static_cast<double>(sum) / count);
            text += "  (average " + std::string(average.data()) + ")";
        } else {
            text += " none";
        }
        text += '\n';
    }
    std::array<char, 32> fair{};
    std::snprintf(fair.data(), fair.size(), "%.1f", (Read(kLargestRoll) + 1) / 2.0);
    text += "A fair die from 1 to " + std::to_string(Read(kLargestRoll)) + " averages " + fair.data() + ".\n";
    if (fixed) text += "* chosen by a card, not in the average\n";
    if (prize) text += "( ) rolled for a prize, not in the average\n";
    if (!g_complete) text += "The match was resumed, and its first rolls are missing.\n";
    std::string mods;
    for (const auto& mod : FsMods::Loaded())
        if (mod.active) mods += (mods.empty() ? "" : ", ") + mod.name;
    return text + "Mods: " + (mods.empty() ? "none" : mods) + '\n';
}

} // namespace FsDice
