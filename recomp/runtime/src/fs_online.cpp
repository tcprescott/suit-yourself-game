#include "fs_online.h"

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <mutex>
#include <system_error>

#include <toml.hpp>

#include "fs_build_name.h"
#include "fs_home_server.h"
#include "runtime_config.h"

namespace FsOnline {

// Our server. This is the only place in the game that has its address; relay/public/app.js,
// relay/public/privacy.html and installer/app/suit_yourself/agreement.py have it too.
static constexpr const char* kRelay = "wss://online.suit-yourself.synack.live";

static constexpr const char* kHere = "here";

static std::mutex g_lock;
// The setting: nothing for ours, "here", or an address.
static std::string& Setting() {
    static std::string setting = [] {
        if (const char* test = std::getenv("FS_TEST_RELAY")) return std::string(test);
        try {
            const std::string other = toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), "online", "server", std::string());
            return other == kRelay ? std::string() : other;
        } catch (const std::exception&) {
            return std::string();    // no settings yet, or a broken file, which other code reports
        }
    }();
    return setting;
}

std::string WhichServer() {
    const std::lock_guard lock(g_lock);
    return Setting();
}

Place Where() {
    const std::string which = WhichServer();
    return which.empty() ? Place::Ours : which == kHere ? Place::Here : Place::Other;
}

void Choose(Place place, const std::string& address) {
    const std::string which = place == Place::Ours || address == kRelay ? "" : place == Place::Here ? kHere : address;
    {
        const std::lock_guard lock(g_lock);
        Setting() = which;
    }
    RuntimeConfigFile::WriteSetting("online", "server", RuntimeConfigFile::FormatString(which));
    if (which != kHere) FsHomeServer::Stop();
}

std::string Server() {
    const std::string which = WhichServer();
    return which.empty() ? kRelay : which == kHere ? FsHomeServer::Address() : which;
}

std::string Connect() {
    if (Where() == Place::Here) FsHomeServer::Start();
    return Server();
}

bool OnTestServer() {
    static const bool here = [] {
        const char* const test = std::getenv("FS_TEST_RELAY");
        const std::string server = test == nullptr ? "" : test;
        return server.rfind("ws://127.0.0.1:", 0) == 0 && server.find('@') == std::string::npos;
    }();
    return here;
}

bool IsOurs() { return Where() == Place::Ours; }
std::string OurAddress() { return "https" + std::string(kRelay).substr(3); }

uint32_t Build() { return FS_BUILD_NUMBER; }

netplay::ClientConfig ClientSettings() {
    netplay::ClientConfig config;
    std::error_code error;
    if (const auto folder = RuntimeConfigFile::ExecutableDirectory()) {
        const auto file = *folder / "cacert.pem";
        if (std::filesystem::is_regular_file(file, error)) config.caFile = RuntimeConfigFile::PathToUtf8(file);
    }
    return config;
}

std::string Describe(netplay::ErrorCode error) {
    if (error == netplay::ErrorCode::NotSecure && ClientSettings().caFile.empty())
        return "A secure connection isn't possible, because the file cacert.pem is missing from the game's folder. Installing the game again brings it back.";
    return netplay::describe(error);
}

} // namespace FsOnline
