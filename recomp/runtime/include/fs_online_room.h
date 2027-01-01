// The room that this player hosts or has joined: who is in it, and what they send each other. The screens are in
// hle/fs_online_menu.cpp, and the match in hle/fs_online_match.cpp. Everything here runs on the game's thread; the
// connection has a second one, which only keeps it alive.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "fs_match_lines.h"
#include "netplay/delivery.h"
#include "netplay/protocol.h"

namespace OnlineRoom {

enum class State { None, Connecting, Open };

// Whether there is a relay to play over.
bool Available();
// Make a room, or go to one. What went wrong is in Problem().
void Host();
void Join(const std::string& code);
void JoinListed(const std::string& id);    // from the public list, see fs_room_browser.h
// To see its matches without a seat; see fs_online_watch.h.
void Watch(const std::string& code);
void WatchAgain(const std::string& code);    // after the connection was lost
bool IsWatching();
// The host has been asked whether we may.
bool AsksToWatch();
// The room that Join was asked for last, if its match had begun or it was full, so that watching is all that is left.
// Reading it forgets it.
std::string TakeWatchable();
// `why` is for TakeProblem.
void Leave(const std::string& why = {});

State Where();
bool IsHost();
uint8_t Self();              // our number; the host is 0
std::string Code();
// Names of the players by number, empty for nobody.
const std::array<std::string, netplay::kMaxPlayers>& Players();
int PlayerCount();
// Why the last room is gone or couldn't be opened, or empty. Reading it forgets it.
std::string TakeProblem();
// Whether that was because the host has a newer version than this player.
bool TakeHostIsNewer();
// Changes with everything above, for screens that show it.
uint32_t Changes();
void Changed();
// A name from somebody else, without the characters that begin a command in the game's own texts.
std::string Harmless(std::string name);

// What this player's own room says in the public list, or nothing to keep it out. A new room starts outside it.
void ShowInList(const std::optional<netplay::Listing>& listing);
enum class InList { Private, Asking, Yes, Refused };
InList Listed();
netplay::ListState WhyRefused();    // Off when the server has no list

// This player's own name. It is kept in Config.toml.
std::string Name();
void SetName(const std::string& name);

// What the host chose for the matches of this room. Seconds for a decision, or 0 for no limit.
int MoveSeconds();
void SetMoveSeconds(int seconds);
// What a player gets when that is up, in seconds, and after how many turns they have it again. See fs_turn_limit.h.
int ExtraSeconds();
int ExtraEvery();
void SetExtraTime(int seconds, int every);

// The host can pause the match, and so can more than half of the players. This player's own wish:
void WantPause(bool pause);
bool WantsPause();
// Whether the match stands still, for that or because somebody's connection was lost.
bool Paused();
// Who wants one, for everybody to see, or empty. With `untilPress`, this player's own wish ends with the next button.
std::string PauseText(bool untilPress);
// Somebody, perhaps this player, has lost the connection and may come back: recomp/docs/coming-back.md. The host can go
// on without them, and whoever lost it, or waits for the host, can play on alone.
bool Waits();
bool CanStopWaiting();
void StopWaiting();
// What has just happened in the room, such as who has gone from the match, for a few seconds each.
std::vector<FsMatchLines::Line> News();
void Tell(std::string news, const char* tag = "Online");

// For QuickChat: tells the others the number of a phrase.
void SayPhrase(uint8_t phrase);

// For the match. Nobody can join while the room is locked. The board's name is only counted.
// What is for everybody is numbered, and arrives even if a connection breaks or the server starts again.
void Send(uint8_t to, const netplay::Bytes& message);
void MatchStarts();
bool Locked();      // by the match, for everybody in the room
// Up to where this copy has everybody's messages; for somebody who starts to watch, who begins there. False when something is missing.
netplay::Delivery::Numbers MailNumbers();
bool MailStartsAt(const netplay::Delivery::Numbers& numbers);
bool LacksMail();
// For whoever sends what no honest game would: the host sends them away, and anybody else leaves the host's room.
void Refuse(uint8_t player);
// The host sends a player away.
void Remove(uint8_t player);
// The same for good, because the person hosting wants it: nobody from the player's network can come back to this room.
// An older server only sends them away.
void Ban(uint8_t player);
bool CanBan();
void Lock(const std::string& board);
void Unlock();
// For the host, by fs_online_watch.cpp.
bool CanBeWatched();
void AllowWatchers(netplay::Watching who);
void LetWatcherIn(uint8_t watcher);
void RemoveWatcher(uint8_t watcher);
void SendToWatcher(uint8_t watcher, const netplay::Bytes& message);

// Once a frame, whatever the game is doing.
void EveryFrame();

} // namespace OnlineRoom
