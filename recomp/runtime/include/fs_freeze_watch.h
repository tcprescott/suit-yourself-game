#pragma once
// Decides when the game has frozen, from two counters that it is shown about once a second. It knows nothing of the game or of
// clocks, so tests/unit/freeze_watch.cpp can try it alone. A sleeping or stopped computer makes no calls, so that never counts.
#include <cstdint>
#include <utility>

namespace FsFreeze {

struct Seen {
    std::uint32_t game = 0;      // goes up when the game does something: a frame, a file it read, a prepared shader
    std::uint32_t window = 0;    // goes up when the window looks at what the player did
    std::uint64_t drawn = 0;     // goes up when the thread that draws has done something
    bool drawing = false;        // and whether it still has something to do
    bool working = false;        // the program used a good part of a processor core since the last look
    bool shown = true;           // a hidden window may have to wait for the system until somebody looks at it again
};

enum class News { None, Froze, GoesOn };

class Watch {
public:
    static constexpr int kFrozen = 10;    // looks without a sign of life
    // The same while the game waits for its picture. With new shaders, one can take a slow computer much longer.
    static constexpr int kFrozenDrawing = 30;
    // And so many more in which the program works hard meanwhile: drivers build shaders on their own, without a sign. Not for ever,
    // because a program that goes round in circles works hard too.
    static constexpr int kWorking = 150;

    News look(const Seen& now) {
        const bool game = now.game != last_.game, window = now.window != last_.window;
        // While the window answers, the game isn't waiting for the picture, and drawing says nothing about it.
        const bool waits = now.drawing && !window, drew = waits && now.drawn != last_.drawn;
        last_ = now;
        // Before the first frame, the game is still being prepared.
        if (!begun_ && !game) return News::None;
        begun_ = true;
        // The whole program waited for something, such as a window of the system, and that is over.
        const bool back = window && silent_ >= kWaited && !gameOnly_;
        silent_ = window ? 0 : silent_ + 1;
        if (game || back || drew) return rest();
        if (frozen_) {
            ++still_;
        } else if (now.shown) {
            ++still_;
            if (waits && now.working && worked_ < kWorking) {
                ++worked_;
                return News::None;
            }
            if (++quiet_ < (waits ? kFrozenDrawing : kFrozen)) return News::None;
            frozen_ = true;
            gameOnly_ = silent_ < kWaited;
            return News::Froze;
        }
        return News::None;
    }

    // Starts counting again, also after the computer slept.
    News rest() {
        still_ = quiet_ = worked_ = 0;
        gameOnly_ = false;
        return std::exchange(frozen_, false) ? News::GoesOn : News::None;
    }

    bool frozen() const { return frozen_; }
    // The window still answered, so only the game itself stands still.
    bool gameOnly() const { return gameOnly_; }
    int still() const { return still_; }

private:
    static constexpr int kWaited = 3;
    Seen last_;
    bool begun_ = false, frozen_ = false, gameOnly_ = false;
    int still_ = 0, quiet_ = 0, worked_ = 0, silent_ = 0;    // quiet_ and worked_ are parts of still_
};

} // namespace FsFreeze
