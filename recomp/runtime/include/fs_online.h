// Playing online, and the room that phones join: what every user of libs/netplay in the game shares.
#pragma once

#include <cstdint>
#include <string>

#include "netplay/client.h"

namespace FsOnline {

// Where the server is: ours, unless the player chose another (fs_server_screen.cpp). In Config.toml that is
// [online] server = "ws://192.168.1.20:24517", or "here" for this computer.
enum class Place { Ours, Here, Other };
Place Where();
void Choose(Place place, const std::string& address = {});    // only while no room is open

std::string Server();       // its address. For this computer it is the one for others on the home network
std::string Connect();      // the same, for when something is about to connect: starts the server if it runs in the game
std::string WhichServer();  // for settings that belong to one server: empty for ours, "here", or the address
bool IsOurs();              // whether that is our server. Another one has rules of its own; see fs_privacy.h
std::string OurAddress();   // its page: "https://example.org"

// Whether FS_TEST_RELAY names a server on this computer. Test switches that change an online match only work there, so
// that they are no use against other people.
bool OnTestServer();

// This build's number. Everyone in a room must have the same one, and the higher one is the newer game.
uint32_t Build();

// The settings for a netplay::Client, with the certificates that the game trusts.
netplay::ClientConfig ClientSettings();

// Why a room closed or didn't open, for the player, in English.
std::string Describe(netplay::ErrorCode error);

} // namespace FsOnline
