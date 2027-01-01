#include "community/worker.h"

#include <exception>

namespace community {

Worker::~Worker() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
        work_.clear();
    }
    wake_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void Worker::add(std::function<void()> work) {
    const std::lock_guard lock(mutex_);
    work_.push_back(std::move(work));
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    wake_.notify_one();
}

void Worker::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [&] { return stop_ || !work_.empty(); });
        if (stop_) return;
        const auto work = std::move(work_.front());
        work_.pop_front();
        lock.unlock();
        try {
            work();
        } catch (const std::exception&) {
            // Running out of memory over a stranger's file must not end the game. The work stays undone.
        }
        lock.lock();
    }
}

} // namespace community
