// The server for online rooms and phones, run by the game itself for the home network. See libs/netplay/include/netplay/server.h.
#pragma once

#include <string>

namespace FsHomeServer {

// For the others: "ws://192.168.1.20:24517". The same whether it runs or not.
std::string Address();
// Runs until Stop() or the end of the game. When it can't, for example because another copy of the game on this computer
// already has one, that says so in the log, and connecting shows whether there is one.
void Start();
void Stop();

} // namespace FsHomeServer
