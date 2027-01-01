// A room server without Cloudflare: for a home network, for a small server of one's own, and for tests. It speaks the
// same protocol as the relay on Cloudflare (see /relay), without encryption, which a web server in front can add. The
// roomserver command runs it on its own, and the game can run it inside the host's PC. See recomp/docs/own-server.md.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace netplay {

// Something that a browser may ask for, such as the page for phones.
struct WebFile {
    std::string path;  // "/app.js", or "/" for the first page.
    std::string type;  // "text/html; charset=utf-8"
    std::string data;
};
std::vector<WebFile> phonePage();  // From /relay/public, without our privacy policy.

// This computer's address on its own network, such as "192.168.1.20", or nothing. Nothing is sent to find it.
std::string localAddress();

struct ServerConfig {
    std::string bindAddress;  // Empty means every address.
    uint16_t port = 0;        // 0 picks a free port.
    size_t maxConnections = 512;
    size_t maxConnectionsPerNetwork = 32;
    size_t maxRooms = 128;
    size_t maxQueuedBytes = 1024 * 1024;  // Per player, before a stalled one is dropped.
    size_t bytesPerSecond = 256 * 1024;   // Per player, averaged.
    size_t burstBytes = 1024 * 1024;
    int wrongCodesPerMinute = 10;  // Per network.
    int roomsPerMinute = 0;        // The same; 0 for any number. Everybody at home counts as one network.
    int joinsPerMinute = 0;
    int returnsPerMinute = 0;      // Players who come back, who all do so at once after a restart.
    // Phones in a room with kFeatureCrowd, which count on their own: a party is in one network.
    size_t maxCrowdPerNetwork = 300;
    int crowdJoinsPerMinute = 0;
    size_t crowdBytesPerSecond = 1024 * 1024;  // To all phones of such a room together, averaged.
    size_t crowdBurstBytes = 8 * 1024 * 1024;
    bool list = true;              // Whether rooms can be in the public list.
    int listedPerNetwork = 0;      // How many of them, 0 for any number.
    int readersPerNetwork = 0;     // Who have the list open.
    int listEveryMs = 1000;        // How often a reader hears of changes, at most.
    // A web server in front passes connections on, and says in X-Forwarded-For whose they are. Nobody else may reach the
    // port then, or they could claim to be anyone.
    bool behindProxy = false;
    std::vector<WebFile> files;    // Without them a browser gets nothing.
    double messagesPerSecond = 100;  // Per player, after a first four seconds' worth.
    double phoneMessagesPerSecond = 10;
    int requestTimeoutMs = 10'000;
    int silenceTimeoutMs = 50'000;  // Phones may sleep.
    int waitForHostMs = 600'000;    // In a room whose host has a key.
    int waitForPlayerMs = 120'000;  // In a match, for whoever lost their connection. For all of them after a restart.
    uint32_t moveAfterMs = 10'000;       // While finishing: when a match with somebody away goes on at the server that takes over.
    int longestRoomMs = 24 * 3600 * 1000;  // Then a room closes, whatever happens in it. The privacy policy promises this.
    std::function<void(const std::string&)> log;  // Never given names, codes or addresses.
};

class Server {
public:
    explicit Server(ServerConfig config);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Returns an empty string, or what went wrong.
    std::string start();
    uint16_t port() const;
    // Handles whatever is waiting, for at most about timeoutMs when idle.
    void poll(int timeoutMs);
    void run(const std::atomic<bool>& stop);
    // From now on nobody can open a room, and nothing is in the public list, but whoever is in a room can finish. A room
    // whose match hasn't started closes. The server can end when roomCount() is 0.
    void finishUp();

    size_t connectionCount() const;
    size_t roomCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace netplay
