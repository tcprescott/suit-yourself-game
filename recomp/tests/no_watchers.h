// OnlineWatch for tests of a room without anybody who watches.
#pragma once
#include "fs_online_watch.h"

namespace OnlineWatch {
netplay::Watching Allowed() { return netplay::Watching::Nobody; }
void Allow(netplay::Watching) {}
std::string OwnCode() { return {}; }
void OwnCode(const std::string&) {}
bool Possible() { return false; }
std::vector<Watcher> Asking() { return {}; }
std::vector<Watcher> Watchers() { return {}; }
std::string NameList() { return {}; }
std::string Text() { return {}; }
bool Active() { return false; }
bool Insists() { return false; }
bool WantsOut() { return false; }
bool Lost(netplay::ErrorCode) { return false; }
bool Received(uint8_t, const netplay::Bytes&, uint32_t) { return false; }
bool PlayerLeft(uint8_t, uint32_t, bool) { return false; }
void SendAway(const Watcher&) {}
void LetIn(const Watcher&) {}
void Asked(uint8_t, const std::string&) {}
void Joined(uint8_t, const std::string&) {}
void Left(uint8_t) {}
void Waits() {}
void LineLost() {}
void AskFirst() {}
void Stop() {}
void RoomOpens() {}
void RoomClosed() {}
void FeaturesKnown() {}
void EveryFrame() {}
} // namespace OnlineWatch
