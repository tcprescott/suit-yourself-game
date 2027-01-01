#include "fs_home_server.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

#include "netplay/protocol.h"
#include "netplay/server.h"
#include "runtime_log.h"

namespace FsHomeServer {
namespace {

// It has a thread of its own, so that a game that loads for a while doesn't keep the others waiting.
class Running {
public:
    static std::unique_ptr<Running> Begin() {
        netplay::ServerConfig config;
        config.port = netplay::kDefaultPort;
        config.maxRooms = 16;
        config.files = netplay::phonePage();
        auto running = std::unique_ptr<Running>(new Running(std::move(config)));
        const std::string error = running->server_.start();
        if (!error.empty()) {
            RT_LOG(RT_TAG_RUNTIME) << "Online: no server on this computer: " << error << std::endl;
            return nullptr;
        }
        running->thread_ = std::thread([server = running.get()] { server->server_.run(server->stop_); });
        RT_LOG(RT_TAG_RUNTIME) << "Online: this computer is the server now" << std::endl;
        return running;
    }
    ~Running() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
    }

private:
    explicit Running(netplay::ServerConfig config) : server_(std::move(config)) {}
    netplay::Server server_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

std::mutex g_lock;
std::unique_ptr<Running> g_running;

} // namespace

std::string Address() {
    // Asked every time, because a laptop can change its network. Without one, only this computer can play.
    const std::string own = netplay::localAddress();
    return "ws://" + (own.empty() ? std::string("127.0.0.1") : own) + ":" + std::to_string(netplay::kDefaultPort);
}

void Start() {
    const std::lock_guard lock(g_lock);
    if (!g_running) g_running = Running::Begin();
}

void Stop() {
    const std::lock_guard lock(g_lock);
    g_running.reset();
}

} // namespace FsHomeServer
