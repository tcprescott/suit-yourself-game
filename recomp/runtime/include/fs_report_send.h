// Sends a problem report to the inbox (server/inbox/README.md), with the system's curl.
#pragma once

#include <atomic>
#include <memory>
#include <string>

namespace FsReportSend {

struct Work {
    std::atomic<bool> done{false};
    // Only to be read once it is done.
    bool sent = false;
    std::string message;    // for the player
};
// Returns at once. `body` is one line of JSON and the packed report.
std::shared_ptr<Work> Start(std::string body);

} // namespace FsReportSend
