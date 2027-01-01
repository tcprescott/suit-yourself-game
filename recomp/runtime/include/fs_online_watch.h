// Watching a match of others over a room (recomp/docs/watching.md). On the host: who may watch, and what they get to
// catch up. On the computer of somebody who watches: getting into the match and out of it, and back after a lost
// connection. Everything here runs on the game's thread, except what says otherwise.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "netplay/protocol.h"

struct CpuContext;

namespace OnlineWatch {

// ---- For the host; any thread ----

// Who may watch this player's rooms. It is kept in Config.toml.
netplay::Watching Allowed();
void Allow(netplay::Watching who);
std::string Describe(netplay::Watching who);    // for a button, in English: "anyone with the code"
// The code for watching, if there is one.
std::string OwnCode();
// Whether the relay lets people watch at all. Older ones don't.
bool Possible();
struct Watcher {
    uint8_t number;    // for SendAway; only the host has it
    std::string name;
};
// Those who are sent away have to be let in from then on, in this room.
void SendAway(const Watcher& who);
// Who has asked and waits for an answer: LetIn or SendAway.
std::vector<Watcher> Asking();
void LetIn(const Watcher& who);
// So many had to be refused that the question should wait until the host looks for it.
bool Insists();

// ---- For everybody; any thread ----

std::vector<Watcher> Watchers();
std::vector<std::string> Names();
std::string NameList();    // "Ben, Anna"

// ---- For whoever watches ----

bool Active();              // is in a room only to watch
void Stop();                // leaves the match and the room
// "You are watching. ..." for the first seconds, or what keeps the match from going on. Otherwise empty.
std::string Text();

// The "Watching" window, opened from the menu bar (F10).
void DrawWindow();

// ---- For OnlineRoom ----

void RoomOpens();                                                // made, joined, or watched
void RoomClosed();
void LineLost();                                                 // The host's, who may come back. So may whoever watched.
void AskFirst();                                                 // for the rest of this room
bool Lost(netplay::ErrorCode error);                             // true: it will be tried again
void FeaturesKnown();
void OwnCode(const std::string& code);
void Asked(uint8_t watcher, const std::string& name);
void Waits();                                                    // for the host's answer
void Joined(uint8_t watcher, const std::string& name);
void Left(uint8_t watcher);
// True if it was for this file, or has to wait until the match so far is here.
bool Received(uint8_t from, const netplay::Bytes& message, uint32_t number);
bool PlayerLeft(uint8_t player, uint32_t number, bool extra);
void EveryFrame();

// ---- For OnlineMatch ----

void OutOfStep();
void NextMatch();           // The host has begun another match while this one still runs here.
bool StandsStill();         // until the match so far is here again
bool WantsOut();
void MatchEnding();

// What is held in this frame: Back twice stops watching.
void NoteButtons(uint32_t held);

} // namespace OnlineWatch
