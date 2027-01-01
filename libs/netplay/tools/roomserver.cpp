// Runs the room server on its own. recomp/docs/own-server.md is the guide for it.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#ifndef _WIN32
#include <limits.h>
#include <sys/resource.h>
#endif

#include "netplay/protocol.h"
#include "netplay/server.h"
#ifdef SERVER_INBOX
#include "inbox.h"
#endif

namespace {
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

std::atomic<int> asked{0};  // How often to stop.
void onSignal(int) { ++asked; }

int usage() {
    std::fprintf(stderr,
        "Runs a server for online matches of Suit Yourself. Without options it is ready for players at home.\n\n"
        "  --port PORT         listen on this port instead of 24517\n"
        "  --bind ADDRESS      listen on this address only, such as 127.0.0.1\n"
        "  --behind-proxy      a web server in front adds the encryption and says who connects, in X-Forwarded-For\n"
        "  --no-list           no public list of rooms: players need a code\n"
        "  --max-rooms N       at most this many rooms at once (1000)\n"
        "  --finish MINUTES    when told to stop, let matches go on for up to this long (0)\n"
        "  --pages FOLDER      show the files in this folder too: privacy.html as /privacy\n"
        "  --no-limits         any number of rooms and players from one network, for tests\n"
        "  --quiet             write no log\n");
    return 2;
}

bool number(const char* text, unsigned long least, unsigned long most, unsigned long& out) {
    char* end = nullptr;
    out = std::strtoul(text, &end, 10);
    return *text >= '0' && *text <= '9' && *end == '\0' && out >= least && out <= most;
}

// Only files directly in the folder, of kinds that a page needs.
bool addPages(const char* folder, std::vector<netplay::WebFile>& files) {
    const struct { const char *ending, *type; } kinds[] = {
        {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".txt", "text/plain; charset=utf-8"},
        {".js", "text/javascript; charset=utf-8"}, {".png", "image/png"}, {".svg", "image/svg+xml"}, {".jpg", "image/jpeg"}};
    std::error_code error;
    for (fs::directory_iterator it(fs::u8path(folder), error), end; !error && it != end; it.increment(error)) {
        for (const auto& kind : kinds) {
            if (it->path().extension() != kind.ending || !it->is_regular_file(error)) continue;
            std::ifstream in(it->path(), std::ios::binary);
            netplay::WebFile file;
            file.type = kind.type;
            file.path = "/" + (kind.ending == std::string(".html") ? it->path().stem() : it->path().filename()).u8string();
            file.data.assign(std::istreambuf_iterator<char>(in), {});
            if (!in) return false;
            files.insert(files.begin(), std::move(file));  // Before ours, so that they can replace it.
        }
    }
    return !error;
}
}  // namespace

int main(int argc, char** argv) {
#ifdef SERVER_INBOX
    if (argc > 1 && std::string(argv[1]) == "inbox") return inbox::run(argc - 2, argv + 2);  // See server/inbox.
#endif
    netplay::ServerConfig config;
    config.port = netplay::kDefaultPort;
    config.roomsPerMinute = 10;  // The same as on the relay.
    config.joinsPerMinute = 40;
    config.crowdJoinsPerMinute = 900;  // All phones of a party come back at once, perhaps more than once.
    config.returnsPerMinute = 240;  // A game tries about 15 times a minute.
    config.listedPerNetwork = 2;
    config.readersPerNetwork = 8;
    config.files = netplay::phonePage();
    config.log = [](const std::string& text) {
        char stamp[32];
        const std::time_t now = std::time(nullptr);
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
        std::printf("%s %s\n", stamp, text.c_str());
        std::fflush(stdout);
    };
    bool unlimited = false;
    unsigned long rooms = 1000, finish = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
        unsigned long n = 0;
        if (arg == "--quiet") { config.log = nullptr; continue; }
        if (arg == "--no-list") { config.list = false; continue; }
        if (arg == "--behind-proxy") { config.behindProxy = true; continue; }
        if (arg == "--no-limits") { unlimited = true; continue; }
        if (!value) return usage();
        ++i;
        if (arg == "--bind") config.bindAddress = value;
        else if (arg == "--port" && number(value, 1, 65535, n)) config.port = static_cast<uint16_t>(n);
        else if (arg == "--max-rooms" && number(value, 1, 100000, n)) rooms = n;
        else if (arg == "--finish" && number(value, 0, 1440, n)) finish = n;
        else if (arg == "--pages") {
            if (addPages(value, config.files)) continue;
            std::fprintf(stderr, "Can't read the folder %s.\n", value);
            return 1;
        } else return usage();
    }
    config.maxRooms = rooms;
    config.maxConnections = rooms * (netplay::kMaxPlayers + netplay::kFewPhones);  // Few rooms have a crowd.
    if (unlimited) {
        config.roomsPerMinute = config.joinsPerMinute = config.crowdJoinsPerMinute = config.returnsPerMinute = config.listedPerNetwork = config.readersPerNetwork = 0;
        config.maxConnectionsPerNetwork = config.maxCrowdPerNetwork = config.maxConnections;
    }
#ifndef _WIN32
    // One file each, and most systems start with 1024.
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0) {
        files.rlim_cur = files.rlim_max;
#ifdef __APPLE__
        files.rlim_cur = std::min<rlim_t>(files.rlim_cur, OPEN_MAX);
#endif
        setrlimit(RLIMIT_NOFILE, &files);
    }
#endif
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    netplay::Server server(config);
    const std::string error = server.start();
    if (!error.empty()) {
        std::fprintf(stderr, "%s\n", error.c_str());
#ifdef _WIN32
        if (argc == 1) std::getchar();  // Or its window would be gone at once.
#endif
        return 1;
    }
    if (config.log) {
        config.log("listening on port " + std::to_string(server.port()));
        const std::string address = netplay::localAddress();
        if (!config.behindProxy && config.bindAddress.empty() && !address.empty()) {
            const std::string port = std::to_string(server.port());
            std::printf("\nPlayers on the same network choose \"Another server\" in the game and type  %s%s\n"
                        "Phones open  http://%s:%s\nPress Ctrl+C to stop.\n\n", address.c_str(), server.port() == netplay::kDefaultPort ? "" : (":" + port).c_str(),
                        address.c_str(), port.c_str());
            std::fflush(stdout);
        }
    }
    while (!asked) server.poll(250);
    if (finish) {
        server.finishUp();
        if (config.log) config.log("stopping once the matches are over: " + std::to_string(server.roomCount()) + " open");
        const auto end = Clock::now() + std::chrono::minutes(finish);
        while (server.roomCount() && Clock::now() < end && asked < 2) server.poll(250);
        for (int i = 0; i < 10; ++i) server.poll(20);  // The last goodbyes.
    }
    if (config.log) config.log("stopped");
    return 0;
}
