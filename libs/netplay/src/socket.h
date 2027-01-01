// A thin layer over the operating system's TCP sockets. Private to the library.
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <poll.h>
#include <sys/socket.h>
#endif

#include <cstdint>
#include <string>
#include <vector>

namespace netplay::net {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNone = INVALID_SOCKET;
#else
using Socket = int;
constexpr Socket kNone = -1;
#endif
using PollFd = struct pollfd;

struct Address {
    sockaddr_storage storage{};
    int length = 0;
};

enum class Io { Done, WouldBlock, Closed };

void init();
void closeSocket(Socket s);
void shutdownWrite(Socket s);
// All sockets are non-blocking. An empty bind address means every address.
Socket listenOn(const std::string& bindAddress, uint16_t port, std::string& error);
uint16_t localPort(Socket s);
// `from` identifies the caller's network: the IPv4 address, or the IPv6 /64.
std::string networkOf(const std::string& address);  // The same for a written address, or nothing if it isn't one.
std::string localAddress();  // See netplay::localAddress.
Socket acceptOne(Socket listener, std::string& from);
std::vector<Address> resolve(const std::string& host, uint16_t port);  // Blocks.
Socket startConnect(const Address& address);
bool connectFinished(Socket s);  // Call once the socket is writable. True if connected.
Io receive(Socket s, uint8_t* buffer, size_t size, size_t& got);
Io transmit(Socket s, const uint8_t* data, size_t size, size_t& sent);
int lastError();  // The system's number for why the last receive or transmit failed.
int pollAll(std::vector<PollFd>& fds, int timeoutMs);

}  // namespace netplay::net
