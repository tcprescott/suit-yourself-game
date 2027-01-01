// See fs_freeze.h. What counts as frozen is in fs_freeze_watch.h.
#include "fs_freeze.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/resource.h>
#endif

#include <SDL3/SDL_video.h>
#include <aurora/aurora.h>
#include <aurora/gfx.h>

#include "fs_freeze_watch.h"
#include "fs_host_trace.h"
#include "gx_worker.h"
#include "runtime_log.h"

namespace FsFreeze {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace freeze_detail {
// Simple values only: the thread goes on while the program ends.
std::atomic_uint32_t g_game{0}, g_window{0};
std::atomic_bool g_shown{true}, g_stopped{false};

bool Shown() {
    SDL_Window* const window = aurora_get_window();
    if (window == nullptr) return true;
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    if ((flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) != 0) return false;
    // Wayland lets a window that nobody sees wait for its next picture, and doesn't always say that it's covered.
    static const bool wayland = [] {
        const char* const driver = SDL_GetCurrentVideoDriver();
        return driver != nullptr && std::strcmp(driver, "wayland") == 0;
    }();
    return !wayland || (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
}

// Processor time of the whole program so far, in microseconds.
std::int64_t Worked() {
#if defined(_WIN32)
    FILETIME created, ended, system, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &ended, &system, &user)) return 0;
    const auto micros = [](const FILETIME& time) { return (std::int64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 10; };
    return micros(system) + micros(user);
#else
    rusage used{};
    if (getrusage(RUSAGE_SELF, &used) != 0) return 0;
    return (std::int64_t{used.ru_utime.tv_sec} + used.ru_stime.tv_sec) * 1000000 + used.ru_utime.tv_usec + used.ru_stime.tv_usec;
#endif
}

void WatchGame() {
    using namespace std::chrono_literals;
    Watch watch;
    std::uint64_t shaders = 0;
    std::int64_t worked = Worked();
    for (auto before = std::chrono::system_clock::now();;) {
        std::this_thread::sleep_for(1s);
        if (g_stopped) return;
        const auto now = std::chrono::system_clock::now();    // this clock also runs while the computer sleeps, on every system
        const bool slept = now - before > 5s || now < before;
        const std::int64_t passed = std::chrono::duration_cast<std::chrono::microseconds>(now - before).count();
        before = now;
        const std::int64_t work = Worked();
        const bool working = work - std::exchange(worked, work) > passed / 4;
        // The game waits for a shader that it needs right now. Many at once take a while the first time.
        const AuroraStats& stats = *aurora_get_stats();
        if (const std::uint64_t prepared = std::uint64_t{stats.createdPipelines} << 32 | stats.queuedPipelines; std::exchange(shaders, prepared) != prepared) ++g_game;
        const auto picture = GxWorker::Look();
        const int still = watch.still();
        const News news = slept ? watch.rest() : watch.look({g_game, g_window, picture.done, picture.busy, working, g_shown});
        if (news == News::Froze) {
            const char* const what = watch.gameOnly() ? "the game stands still, but its window still answers"
                                     : picture.busy   ? "it waits for its picture"
                                                      : "nothing in the program answers";
            RT_LOG(RT_TAG_RUNTIME) << "The game froze: no sign of life for " << watch.still() << " seconds, " << what << std::endl;
            // Finding the names takes seconds on Windows, and somebody may close the game meanwhile.
            FsWriteFreezeNote(kNote, what, "");
            FsWriteFreezeNote(kNote, what, FsHostTrace::OfMainThread());
        } else if (news == News::GoesOn) {
            FsRemoveFreezeNote(kNote);
            RT_LOG(RT_TAG_RUNTIME) << "The game goes on, after it stood still for " << still << " seconds" << std::endl;
        }
    }
}
} // namespace freeze_detail
using namespace freeze_detail;

void Beat() {
    static const bool watching = [] {
        FsHostTrace::RememberMainThread();
        std::thread(WatchGame).detach();
        return true;
    }();
    (void)watching;
    Loading();
}

void Stop() { g_stopped = true; }

void Loading() { g_game.fetch_add(1, std::memory_order_relaxed); }

void WindowBeat() {
    g_window.fetch_add(1, std::memory_order_relaxed);
    g_shown.store(Shown(), std::memory_order_relaxed);
}

void ForTest(std::string_view how) {
    if (!how.starts_with("freeze")) return;
    Beat();
    for (int tenths = 0; how != "freeze-short" || tenths < 150; ++tenths) {
        if (how == "freeze-game") WindowBeat();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    // Long enough to be seen, also where no game comes afterwards.
    for (int tenths = 0; tenths < 25; ++tenths) {
        Beat();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}
} // namespace FsFreeze
