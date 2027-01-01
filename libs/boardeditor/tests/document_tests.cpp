#include <algorithm>
#include <cstdio>

#include "boardeditor/document.h"

using namespace boardeditor;
using boardfile::SquareType;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static bool both(const Document& d, int a, int b) {
    return isLinked(d.board(), a, b) && isLinked(d.board(), b, a);
}

// The bank and 7 shops around an empty middle: 0 1 2 / 3 . 4 / 5 6 7
static Document ring() {
    Document d;
    for (int i = 1; i < 9; ++i)
        if (i != 4) d.add(SquareType::Property, i % 3 * 64, i / 3 * 64);
    return d;
}

static void testLinks() {
    Document d = ring();
    CHECK(d.count() == 8);
    CHECK(both(d, 0, 1) && both(d, 0, 3) && both(d, 4, 7) && !isLinked(d.board(), 0, 4));
    for (int i = 0; i < 8; ++i) CHECK(!d.hasCustomPaths(i));

    // A square with a changed turn keeps it when something joins or leaves.
    const int middle = d.add(SquareType::Venture, 64, 64);
    CHECK(d.turnAllowed(middle, 1, 6) && d.turnAllowed(1, 0, middle));
    d.setTurn(middle, 1, 6, false);
    CHECK(d.hasCustomPaths(middle) && !d.hasCustomPaths(1));
    d.remove({3});
    CHECK(d.count() == 8);
    CHECK(!d.turnAllowed(7, 1, 5) && d.turnAllowed(7, 1, 3)); // the middle is 7, below it is 5
    CHECK(d.hasCustomPaths(7));
    d.undo();
    CHECK(both(d, middle, 3) && !d.turnAllowed(middle, 1, 6));
    d.resetPaths({middle});
    CHECK(!d.hasCustomPaths(middle) && d.turnAllowed(middle, 1, 6));

    // Links by hand, over any distance.
    d.toggleLink(2, 5, true);
    CHECK(isLinked(d.board(), 2, 5) && !isLinked(d.board(), 5, 2));
    d.toggleLink(2, 5, false);
    CHECK(!isLinked(d.board(), 2, 5));
    d.toggleLink(2, 5, false);
    CHECK(both(d, 2, 5));
}

static void testMoving() {
    Document d = ring();
    const State before = d.state();
    d.beginMove({7});
    d.moveBy(640, 0);
    CHECK(!isLinked(d.board(), 4, 7));
    d.moveBy(0, 0);
    CHECK(d.state() == before);
    d.moveBy(0, 640);
    d.endMove();
    CHECK(d.square(7).y == 768);
    d.undo();
    CHECK(d.state() == before);
    d.redo();
    CHECK(d.square(7).y == 768 && !d.canRedo());

    // Paths from other programs may be in any order. A click must not change them.
    d.change("", [](State& s) {
        auto& w = s.layouts[0].squares[1].waypoints;
        std::swap(w[0], w[1]);
    });
    const State shuffled = d.state();
    d.beginMove({1});
    d.moveBy(0, 0);
    d.endMove();
    CHECK(d.state() == shuffled);
    d.undo();

    d.beginMove({1});
    d.moveBy(0, 0);
    d.endMove();
    d.undo(); // moving nowhere was not a step
    CHECK(d.state() == before);
}

static void testSteps() {
    Document d;
    for (int cash : {1, 15, 150})
        d.change("cash", [&](State& s) { s.settings.initialCash = cash; });
    d.endStep();
    d.change("cash", [&](State& s) { s.settings.initialCash = 7; });
    d.undo();
    CHECK(d.state().settings.initialCash == 150);
    d.undo();
    CHECK(d.state().settings.initialCash == 1500 && !d.canUndo() && !d.unsaved());
    while (d.count() < 128) CHECK(d.add(SquareType::Venture, d.count() * 64, 640) > 0);
    CHECK(d.add(SquareType::Venture, 0, 6400) == -1);
}

static void testSquares() {
    Document d = ring();
    d.setType({5}, SquareType::BackStreetA);
    CHECK(d.square(5).param == boardfile::kNoSquare);
    d.change("", [](State& s) { s.layouts[0].squares[5].param = 6; });
    const auto copy = d.duplicate({5, 6}, 640, 0);
    CHECK(copy.size() == 2 && d.square(copy[0]).param == copy[1]);
    CHECK(both(d, copy[0], copy[1]) && !isLinked(d.board(), copy[0], 5));
    d.setStart(6);
    CHECK(d.square(0).x == 64 && d.square(0).y == 128 && d.square(6).param == 0);
    d.remove({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    CHECK(d.count() == 1);

    // Every layout has the same squares, but its own positions.
    Document l = ring();
    l.addLayout();
    CHECK(l.layout() == 1);
    l.beginMove({7});
    l.moveBy(640, 0);
    l.endMove();
    l.add(SquareType::Switch, -64, 0);
    CHECK(l.state().layouts[0].squares.size() == 9 && l.state().layouts[0].squares[7].x == 128);
    CHECK(isLinked(l.state().layouts[0], 4, 7) && !isLinked(l.board(), 4, 7));
    l.undo();
    l.undo();
    l.undo();
    CHECK(l.state().layouts.size() == 1 && l.layout() == 0);

    d = ring();
    d.assignShops();
    CHECK(std::all_of(d.board().squares.begin() + 1, d.board().squares.end(),
                      [](const boardfile::Square& s) { return s.shopModel != 0; }));
    CHECK(usualPrice(200) == 34 && usualPrice(0) == 0);
}

int main() {
    testLinks();
    testMoving();
    testSteps();
    testSquares();
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
