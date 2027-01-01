// Work that happens beside the game: downloading and unpacking.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace community {

struct Progress {
    std::atomic<std::uint64_t> done{0}; // bytes so far
    std::atomic<bool> cancel{false};
};

// Downloads `url` to the file `target` and returns once it is done. Returns an empty string on success, otherwise a
// sentence for the player. More than `limit` bytes is an error. It has to look at `cancel` often.
using Fetch = std::function<std::string(const std::string& url, const std::filesystem::path& target, std::uint64_t limit,
                                        Progress& progress)>;

// Asks how many bytes a download would have, without downloading it. Nothing if the site doesn't tell.
using Measure = std::function<std::optional<std::uint64_t>(const std::string& url, Progress& progress)>;

// Does one thing after another on a thread of its own.
class Worker {
public:
    ~Worker();
    void add(std::function<void()> work);

private:
    void run();
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> work_;
    bool stop_ = false;
    std::thread thread_;
};

} // namespace community
