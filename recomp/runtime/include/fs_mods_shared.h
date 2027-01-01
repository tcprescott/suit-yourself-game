// What the fs_mod_*.cpp files share: the mods that are running, and where the match keeps its numbers.
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#pragma once

#include <cstdint>
#include <string>

#include "scripting/host.h"

namespace FsMods {

// Gm::g_board and the squares, districts and players in it.
constexpr uint32_t kBoard = 0x8054CE18u;
constexpr uint32_t kSquareSize = 0x54u;
constexpr uint32_t kDistricts = kBoard + 0x2A00u;
constexpr uint32_t kDistrictSize = 0x78u;
constexpr uint32_t kDistrictCount = 12;
constexpr uint32_t kPlayers = kBoard + 0x2FA0u;
constexpr uint32_t kPlayerSize = 0x4DCu;
constexpr uint32_t kPlayerCount = 4;
constexpr uint32_t kEasyRules = kBoard + 0x53F4u;
constexpr uint32_t kSquareCount = kBoard + 0x5414u;
constexpr uint32_t kCurrentPlayer = kBoard + 0x5448u;
constexpr int32_t kMostCash = 999999;       // the most the game lets a player hold

// The mods, if any that is still on handles this event. Otherwise null, and there is nothing to do.
scripting::Host* Listeners(const char* event);
// All mods that run, or null if there are none.
scripting::Host* RunningMods();
// Whether scripts run at all.
bool AnyScripts();
// Asks again for what is only asked once, as the game starts: the words and what the menus suggest for each board.
void AskAgain();
// The menus' message with this number as it is now, and other words for it until PutMessagesBack.
std::string MessageNow(uint32_t number);
void SetMessageForNow(uint32_t number, const std::string& text);
void PutMessagesBack();
// Writes what the host has to say to the log. Call after asking the mods.
void WriteLog();

// The player, square or district that a pointer means, or -1 for a copy that is not part of the match.
int PlayerAt(uint32_t address);
int SquareAt(uint32_t address);
int DistrictAt(uint32_t address);

inline uint32_t PlayerAddress(int player) { return kPlayers + static_cast<uint32_t>(player) * kPlayerSize; }
inline uint32_t SquareAddress(int square) { return kBoard + static_cast<uint32_t>(square) * kSquareSize; }
inline uint32_t DistrictAddress(int district) { return kDistricts + static_cast<uint32_t>(district) * kDistrictSize; }

// What scripts call a character, from 0, or "" for a number that is none.
constexpr int kCharacterCount = 29;
const std::string& CharacterName(int character);
int CharacterNumber(const std::string& name);   // -1 if there is none
const std::vector<std::string>& CharacterNames();

} // namespace FsMods
