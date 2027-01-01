// What counts as a freeze (fs_freeze_watch.h).
#include "fs_freeze_watch.h"

#include <cstdio>

using namespace FsFreeze;

static int g_wrong = 0;
#define CHECK(what) \
    do { \
        if (!(what)) std::printf("line %d: %s\n", __LINE__, #what), ++g_wrong; \
    } while (false)

// Looks `times` times. The result is the last news, and `at` the look that it came with.
struct Game {
    Watch watch;
    Seen seen;
    int at = 0;
    News run(int times, bool game, bool window) {
        News last = News::None;
        for (int i = 1; i <= times; ++i) {
            seen.game += game;
            seen.window += window;
            if (const News news = watch.look(seen); news != News::None) last = news, at = i;
        }
        return last;
    }
};

int main() {
    {
        Game game;
        CHECK(game.run(500, false, true) == News::None);    // preparing graphics before the first frame
        CHECK(game.run(5, true, true) == News::None);
        CHECK(game.run(9, false, false) == News::None);
        CHECK(game.run(1, false, false) == News::Froze && !game.watch.gameOnly());
        CHECK(game.run(300, false, false) == News::None);    // told once
        CHECK(game.run(1, false, true) == News::GoesOn && !game.watch.frozen());    // a call that took long is over
    }
    {
        Game game;    // the game stands still, and its window doesn't
        game.run(1, true, true);
        CHECK(game.run(12, false, true) == News::Froze && game.at == 10 && game.watch.gameOnly());
        CHECK(game.run(8, false, false) == News::None && game.run(5, false, true) == News::None && game.watch.frozen());    // moving its window changes nothing
        CHECK(game.run(1, true, true) == News::GoesOn);
        CHECK(game.run(10, false, true) == News::Froze);    // and a second time
    }
    {
        Game game;    // loading: nothing but a file now and then
        game.run(1, true, true);
        for (int i = 0; i < 20; ++i) CHECK(game.run(9, false, false) == News::None && game.run(1, true, false) == News::None);
    }
    {
        Game game;    // waiting for a picture that takes long, and then for one that never comes
        game.run(1, true, true);
        game.seen.drawing = true;
        for (int i = 0; i < 5; ++i) {
            CHECK(game.run(25, false, false) == News::None);
            ++game.seen.drawn;
        }
        CHECK(game.run(30, false, false) == News::None && game.run(1, false, false) == News::Froze);
        CHECK(game.run(1, true, false) == News::GoesOn);
    }
    {
        Game game;    // the driver builds shaders for a minute, without a sign
        game.run(1, true, true);
        game.seen.drawing = game.seen.working = true;
        CHECK(game.run(60, false, false) == News::None);
        game.seen.working = false;
        CHECK(game.run(29, false, false) == News::None && game.run(1, true, false) == News::None);
        game.seen.working = true;    // and the drawing thread goes round in circles
        CHECK(game.run(400, false, false) == News::Froze && game.at == 180 && game.watch.still() == 400);
    }
    {
        Game game;    // working hard is no excuse where nothing is drawn
        game.run(1, true, true);
        game.seen.working = true;
        CHECK(game.run(10, false, false) == News::Froze);
    }
    {
        Game game;    // the game stands still, and something is drawn all the same
        game.run(1, true, true);
        game.seen.drawing = true;
        News last = News::None;
        for (int i = 0; i < 10; ++i) ++game.seen.drawn, last = game.run(1, false, true);
        CHECK(last == News::Froze && game.watch.gameOnly());
    }
    {
        Game game;    // the computer sleeps again and again
        game.run(1, true, true);
        for (int i = 0; i < 20; ++i) CHECK(game.run(8, false, false) == News::None && game.watch.rest() == News::None);
    }
    {
        Game game;    // hidden, and then seen again
        game.run(1, true, true);
        game.seen.shown = false;
        CHECK(game.run(500, false, false) == News::None);
        game.seen.shown = true;
        CHECK(game.run(9, false, false) == News::None && game.run(1, false, false) == News::Froze);
    }
    std::puts(g_wrong == 0 ? "all passed" : "FAILED");
    return g_wrong != 0;
}
