#include "socket.h"

#include <algorithm>
#include <cstring>

#ifndef _WIN32
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <unistd.h>
#endif

namespace netplay::net {
namespace {

#ifdef _WIN32
using Len = int;
bool wouldBlock() { const int e = WSAGetLastError(); return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
constexpr int kSendFlags = 0;
#else
using Len = socklen_t;
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS || errno == EINTR; }
#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
#endif

void setOption(Socket s, int level, int name, int value) {
    setsockopt(s, level, name, reinterpret_cast<const char*>(&value), sizeof(value));
}

void prepare(Socket s) {
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    fcntl(s, F_SETFD, FD_CLOEXEC);
#endif
#ifdef SO_NOSIGPIPE
    setOption(s, SOL_SOCKET, SO_NOSIGPIPE, 1);
#endif
    // Decisions are tiny messages, so send each one at once.
    setOption(s, IPPROTO_TCP, TCP_NODELAY, 1);
}

std::string networkOf(const sockaddr_storage& a) {
    if (a.ss_family == AF_INET) {
        const auto& v4 = reinterpret_cast<const sockaddr_in&>(a);
        return std::string(reinterpret_cast<const char*>(&v4.sin_addr), 4);
    }
    const auto& v6 = reinterpret_cast<const sockaddr_in6&>(a);
    const char* p = reinterpret_cast<const char*>(&v6.sin6_addr);
    static const unsigned char kMapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    if (std::memcmp(p, kMapped, 12) == 0) return std::string(p + 12, 4);
    return std::string(p, 8);
}

Socket tryListen(const addrinfo& ai) {
    Socket s = socket(ai.ai_family, SOCK_STREAM, IPPROTO_TCP);
    if (s == kNone) return kNone;
    prepare(s);
#ifdef _WIN32
    setOption(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
    setOption(s, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
    if (ai.ai_family == AF_INET6) setOption(s, IPPROTO_IPV6, IPV6_V6ONLY, 0);
    if (bind(s, ai.ai_addr, static_cast<Len>(ai.ai_addrlen)) == 0 && listen(s, 64) == 0) return s;
    closeSocket(s);
    return kNone;
}

}  // namespace

void init() {
#ifdef _WIN32
    static const int started = [] { WSADATA data; return WSAStartup(MAKEWORD(2, 2), &data); }();
    (void)started;
#endif
}

void closeSocket(Socket s) {
    if (s == kNone) return;
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

void shutdownWrite(Socket s) {
#ifdef _WIN32
    shutdown(s, SD_SEND);
#else
    shutdown(s, SHUT_WR);
#endif
}

Socket listenOn(const std::string& bindAddress, uint16_t port, std::string& error) {
    init();
    const std::string portText = std::to_string(port);
    // "::" also takes IPv4 callers. Fall back for machines without IPv6.
    std::vector<std::string> tries;
    if (bindAddress.empty()) tries = {"::", "0.0.0.0"};
    else tries = {bindAddress};
    for (const std::string& host : tries) {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_flags = AI_PASSIVE | AI_NUMERICHOST;
        addrinfo* found = nullptr;
        if (getaddrinfo(host.c_str(), portText.c_str(), &hints, &found) != 0) continue;
        const Socket s = tryListen(*found);
        freeaddrinfo(found);
        if (s != kNone) return s;
    }
    error = "Can't listen on port " + portText + ". It may be in use, or the address may be wrong.";
    return kNone;
}

uint16_t localPort(Socket s) {
    sockaddr_storage a{};
    Len n = sizeof(a);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) != 0) return 0;
    return ntohs(a.ss_family == AF_INET ? reinterpret_cast<sockaddr_in&>(a).sin_port
                                        : reinterpret_cast<sockaddr_in6&>(a).sin6_port);
}

Socket acceptOne(Socket listener, std::string& from) {
    sockaddr_storage a{};
    Len n = sizeof(a);
    const Socket s = accept(listener, reinterpret_cast<sockaddr*>(&a), &n);
    if (s == kNone) return kNone;
    prepare(s);
    from = networkOf(a);
    return s;
}

std::string networkOf(const std::string& address) {
    init();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST;
    addrinfo* found = nullptr;
    if (address.empty() || getaddrinfo(address.c_str(), nullptr, &hints, &found) != 0) return {};
    sockaddr_storage a{};
    std::memcpy(&a, found->ai_addr, std::min<size_t>(sizeof(a), found->ai_addrlen));
    freeaddrinfo(found);
    return networkOf(a);
}

// Choosing where a datagram would leave this computer sends none.
std::string localAddress() {
    init();
    const Socket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kNone) return {};
    sockaddr_in nobody{}, own{};
    nobody.sin_family = AF_INET;
    nobody.sin_port = htons(9);
    nobody.sin_addr.s_addr = htonl(0xC0000201);  // 192.0.2.1, which is nobody's.
    Len n = sizeof(own);
    char text[INET_ADDRSTRLEN] = "";
    if (connect(s, reinterpret_cast<const sockaddr*>(&nobody), sizeof(nobody)) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&own), &n) == 0)
        inet_ntop(AF_INET, &own.sin_addr, text, sizeof(text));
    closeSocket(s);
    return text;
}

std::vector<Address> resolve(const std::string& host, uint16_t port) {
    init();
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    std::vector<Address> out;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0) return out;
    for (addrinfo* ai = found; ai; ai = ai->ai_next) {
        if (ai->ai_addrlen > sizeof(sockaddr_storage)) continue;
        Address a;
        std::memcpy(&a.storage, ai->ai_addr, ai->ai_addrlen);
        a.length = static_cast<int>(ai->ai_addrlen);
        out.push_back(a);
    }
    freeaddrinfo(found);
    return out;
}

Socket startConnect(const Address& address) {
    const Socket s = socket(address.storage.ss_family, SOCK_STREAM, IPPROTO_TCP);
    if (s == kNone) return kNone;
    prepare(s);
    if (connect(s, reinterpret_cast<const sockaddr*>(&address.storage), static_cast<Len>(address.length)) == 0 ||
        wouldBlock())
        return s;
    closeSocket(s);
    return kNone;
}

bool connectFinished(Socket s) {
    int e = 0;
    Len n = sizeof(e);
    return getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&e), &n) == 0 && e == 0;
}

Io receive(Socket s, uint8_t* buffer, size_t size, size_t& got) {
    got = 0;
    const auto n = recv(s, reinterpret_cast<char*>(buffer), static_cast<int>(size), 0);
    if (n > 0) { got = static_cast<size_t>(n); return Io::Done; }
    if (n < 0 && wouldBlock()) return Io::WouldBlock;
    return Io::Closed;
}

Io transmit(Socket s, const uint8_t* data, size_t size, size_t& sent) {
    sent = 0;
    const auto n = send(s, reinterpret_cast<const char*>(data), static_cast<int>(size), kSendFlags);
    if (n >= 0) { sent = static_cast<size_t>(n); return Io::Done; }
    return wouldBlock() ? Io::WouldBlock : Io::Closed;
}

int lastError() {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

int pollAll(std::vector<PollFd>& fds, int timeoutMs) {
#ifdef _WIN32
    return WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), timeoutMs);
#else
    return poll(fds.data(), static_cast<nfds_t>(fds.size()), timeoutMs);
#endif
}

}  // namespace netplay::net
