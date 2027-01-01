// The time limit of an online match, on one computer and on two that only hear of each other's decisions.
// With: recomp/runtime/src/fs_turn_clock.cpp
#include "fs_turn_clock.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include <string>

using namespace OnlineTimer;
using Plays = TurnClock::Plays;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}
bool near(double a, double b, double by = 0.3) { return std::abs(a - b) <= by; }

constexpr int kMenu = 4, kWalk = 8, kVictory = 0x75, kArcade = 0x7C, kOrder = 2;
constexpr double kFrame = 0.125;    // no rounding

struct Table : TurnClock::Match {
    TurnClock clock;
    std::uint32_t turn = 0;
    std::uint8_t attempt = 0;
    bool ready = true;    // the computer can take over now
    bool up = false;      // and has
    int answered = 0, finished = 0, asked = 0, away = 0, extras = 0, ups = 0;

    explicit Table(Rules rules) {
        clock.rules = rules;
        clock.matchStarts();
    }
    bool decideOnce(int) override { return ready && ++answered; }
    bool finishTurn(int) override { return ready && ++finished && (up = true); }
    void useExtra(int seat) override {
        ++asked;
        check(clock.extends(seat, turn, attempt), "a player can use the extra time that the clock asks for");
    }
    void sendAway(int) override { ++away; }
    void getsExtra(int, int) override { ++extras; }
    void isUp(int, bool) override { ++ups; }

    void begins(std::uint32_t number, int seat) {
        turn = number;
        up = false;
        clock.turnBegins(number, seat);
    }
    void step(int seat, int current, Plays plays = Plays::Here, int mode = kMenu, bool asks = true, double passed = kFrame, bool begun = true) {
        clock.tick();
        if (asks) clock.looks();
        if (up && plays == Plays::Here) plays = Plays::Computer;
        clock.frame({passed, seat, plays, mode, current, begun}, *this);
    }
    void wait(double seconds, int seat, int current, Plays plays = Plays::Here, int mode = kMenu) {
        for (double t = 0; t < seconds; t += kFrame) step(seat, current, plays, mode);
    }
    double left() const { return clock.shows(true).left; }
};

void OneComputer() {
    {
        Table one({60, 0, 4});
        one.begins(0, 1);
        one.wait(59, 1, 1);
        check(near(one.left(), 1) && one.finished == 0 && one.clock.shows(true).runs, "59 seconds are not the whole time");
        for (int i = 0; i < 1000; ++i) one.step(1, 1, Plays::Here, kWalk, false);
        check(near(one.left(), 1) && !one.clock.shows(true).runs, "only the time in which the match waits for the player counts");
        for (int i = 0; i < 100; ++i) one.clock.tick();
        check(near(one.left(), 1) && !one.clock.shows(true).runs, "a pause stops it");
        one.step(1, 1, Plays::Computer);
        check(near(one.left(), 1), "a computer player has no time limit");
        one.ready = false;
        one.wait(5, 1, 1);
        check(one.finished == 0 && one.ups == 0 && one.left() == 0, "it waits until the computer can take over, and shows 0 until then");
        one.ready = true;
        one.wait(1, 1, 1);
        check(one.finished == 1 && one.ups == 1 && one.clock.shows(true).up && !one.clock.shows(true).runs, "the computer takes over");
        check(one.clock.stampFor(1, true).up && one.clock.stampFor(1, true).left == 0, "and the others learn of it");
        one.begins(1, 2);
        one.begins(2, 1);
        one.step(1, 1);
        check(near(one.left(), 60) && !one.clock.shows(true).up, "the next turn has its whole time");
    }
    {
        Table one({60, 0, 4});
        one.begins(0, 1);
        one.step(1, 1, Plays::Here, kMenu, true, 20);
        check(near(one.left(), 60), "a computer that stood still for 20 seconds costs the player nothing");
    }
    {
        Table none({0, 120, 4});
        none.begins(0, 1);
        none.wait(500, 1, 1);
        check(none.finished == 0 && none.asked == 0 && none.clock.shows(true).seat == -1 && none.clock.stampFor(1, false).left == kNoTime, "no limit, no clock");
    }
    // What isn't the player's turn, although it says so.
    for (const int mode : {kOrder, kVictory, kVictory + 1, 0xB5}) {
        Table one({60, 0, 4});
        one.begins(0, 1);
        one.wait(35, 1, 1, Plays::Here, mode);
        check(one.finished == 0 && one.answered == 1, "mode " + std::to_string(mode) + " asks for single answers");
    }
    {
        Table one({60, 0, 4});
        for (int i = 0; i < 300; ++i) one.step(1, 1, Plays::Here, kMenu, true, kFrame, false);
        check(one.finished == 0 && one.answered == 1, "so does what comes before the first turn");
    }
}

void Answers() {
    Table one({120, 120, 4});
    one.begins(0, 0);
    one.wait(20, 0, 0);
    one.wait(29, 1, 0);
    check(one.answered == 0 && near(one.left(), 1) && one.clock.shows(true).seat == 1, "somebody who is asked in another player's turn has 30 seconds");
    one.wait(1.5, 1, 0);
    check(one.answered == 1 && one.finished == 0 && one.asked == 0 && near(one.left(), 30, 1), "then the computer answers once, and the next question has as long");
    one.wait(1, 0, 0);
    check(near(one.left(), 99), "it costs the player whose turn it is nothing");
    one.wait(10, 1, 0);
    check(near(one.left(), 20), "each question has its own time");

    Table quick({10, 0, 4});
    quick.begins(0, 0);
    quick.wait(10.5, 1, 0);
    check(quick.answered == 1, "but never more than a whole turn");

    Table other({120, 0, 4});
    other.begins(0, 0);
    other.wait(59, 1, 0, Plays::Elsewhere);
    check(other.away == 0, "a slow computer elsewhere has 30 seconds more");
    check(other.clock.took(1, {true, kNoTime, false}, other) && near(other.left(), 30), "an answer that the computer gave there");
    other.wait(62, 1, 0, Plays::Elsewhere);
    check(other.away > 0, "after that the player is removed");
    check(!other.clock.took(1, {false, kNoTime, false}, other), "an answer that the player gave");
}

void ArcadeGames() {
    Table one({60, 0, 4});
    one.begins(0, 2);
    one.wait(20, 2, 2);
    one.wait(10, 2, 3, Plays::Here, kArcade);
    check(near(one.left(), 30) && one.clock.shows(true).seat == 2, "in the slime race the turn is still the same player's");
    one.wait(10, 3, 3, Plays::Here, kArcade);
    check(near(one.left(), 20) && one.clock.shows(true).seat == 3, "and the others only answer");
}

// Plays turns of seat 0 with everybody else's in between, and returns how often it still has extra time.
void ExtraTime() {
    Table one({30, 60, 4});
    std::uint32_t turn = 0;
    const auto round = [&](bool slow) {
        one.begins(turn++, 0);
        one.step(0, 0);
        if (slow) one.wait(31, 0, 0);
        const int saved = one.clock.saved(0);
        for (int seat = 1; seat < 4; ++seat) one.begins(turn++, seat);
        return saved;
    };
    one.begins(0, 0);
    one.step(0, 0);
    check(one.clock.shows(true).extra == 1, "everybody starts with one");
    one.wait(30.5, 0, 0);
    check(one.asked == 1 && one.extras == 1 && one.finished == 0 && near(one.left(), 59.5, 0.5), "it is used by itself when the time is up");
    check(one.clock.stampFor(0, false).extra && one.clock.shows(true).extra == 0, "and then it is gone");
    one.wait(61, 0, 0);
    check(one.finished == 1 && one.asked == 1, "once in a turn");
    turn = 1;
    for (int seat = 1; seat < 4; ++seat) one.begins(turn++, seat);
    check(round(false) == 0 && round(false) == 0 && round(false) == 0 && round(false) == 1, "another one after four turns");
    for (int i = 0; i < 20; ++i) round(false);
    check(round(false) == 3, "never more than three");
    check(round(true) == 2 && round(true) == 1 && round(true) <= 1, "used one after another");

    Table few({30, 60, 4});
    few.begins(0, 0);
    few.wait(31, 0, 0);
    for (int i = 1; i < 4; ++i) few.begins(static_cast<std::uint32_t>(i), i);
    few.begins(4, 0);
    few.wait(31, 0, 0);
    check(few.asked == 1 && few.finished == 1, "without one left the computer takes over");

    // Back to the beginning of the turn.
    Table back({30, 60, 4});
    back.begins(0, 0);
    back.wait(40, 0, 0);
    back.attempt = 1;
    back.clock.turnAgain(0, 1, true);
    check(back.clock.shows(true).seat == -1, "no clock while the match goes back");
    back.begins(0, 0);
    back.step(0, 0);
    check(near(back.left(), 30) && back.clock.shows(true).extra == 1, "a repaired turn has its whole time and its extra time again");
    back.wait(31, 0, 0);
    check(back.asked == 2 && back.extras == 2 && back.finished == 0, "and can use it again");
    // What was used in the new attempt may arrive before this copy has gone back itself.
    Table early({30, 60, 4});
    early.begins(0, 0);
    check(early.clock.extends(0, 0, 1), "extra time of the next attempt");
    early.clock.turnAgain(0, 1, true);
    early.begins(0, 0);
    early.step(0, 0, Plays::Elsewhere);
    check(early.extras == 1, "counts after going back");

    // Somebody who began to watch later doesn't know who has how many, and believes it.
    Table late({30, 60, 4});
    late.clock.turnAgain(50, 0, false);
    late.begins(50, 0);
    check(late.clock.extends(0, 50, 0) && !late.clock.extends(0, 50, 0), "once for each turn");
    late.step(0, 0, Plays::Elsewhere);
    check(late.extras == 1 && late.clock.shows(true).extra == -1, "a late watcher sees the extra time, but not how many are left");

    Table off({30, 0, 4});
    off.begins(0, 0);
    off.wait(31, 0, 0);
    check(off.finished == 1 && !off.clock.extends(0, 0, 0) && off.clock.shows(true).extra == -1, "a room without extra time");
}

// A player's computer and the host's. What the player decides arrives `delay` seconds later, and the host's match gets to
// the next question only then. `cheats`: the player's copy always says that there is as much time as at the beginning.
struct Pair {
    Table there, host;
    bool cheats;
    double now = 0, delay;
    struct Sent { double at; Stamp stamp; bool extra; };
    std::deque<Sent> mail;
    int here = 0, seen = 0;    // questions answered

    Pair(Rules rules, double delay, bool cheats = false) : there(rules), host(rules), cheats(cheats), delay(delay) {}

    void begins(std::uint32_t turn, int seat) {
        there.begins(turn, seat);
        host.begins(turn, seat);
        here = seen = 0;
    }
    void arrive() {
        while (!mail.empty() && mail.front().at <= now) {
            const Sent sent = mail.front();
            mail.pop_front();
            if (sent.extra) check(host.clock.extends(0, host.turn, 0), "the host lets the player use extra time");
            else host.clock.took(0, sent.stamp, host), ++seen;
        }
    }
    // A question that is answered after so many seconds, or by the computer there, which takes up to `computer`.
    void question(double seconds, double computer = 20) {
        seconds = std::max(seconds, kFrame);
        bool up = there.up;
        for (double t = 0; t < seconds; t += kFrame) {
            if (there.up && !up) up = true, seconds = std::min(seconds, t + computer);
            const int asked = there.asked;
            if (!cheats) there.step(0, 0);
            if (there.asked != asked) mail.push_back({now + delay, {}, true});
            host.step(0, 0, Plays::Elsewhere, kMenu, seen >= here);
            now += kFrame;
            arrive();
        }
        Stamp stamp = there.clock.stampFor(0, there.up);
        if (cheats) stamp = {false, static_cast<std::uint16_t>(there.clock.rules.seconds * 10), false};
        mail.push_back({now + delay, stamp, false});
        ++here;
    }
    void settle() {
        there.step(0, 0, Plays::Here, kWalk, false);    // extra time that came with the last frame is added in the next one
        while (!mail.empty()) {
            host.step(0, 0, Plays::Elsewhere, kMenu, true);
            now += kFrame;
            arrive();
        }
    }
};

void TwoComputers() {
    {
        Pair pair({60, 120, 4}, 0.5);
        pair.begins(0, 0);
        for (const double seconds : {10.0, 20.0, 5.0}) pair.question(seconds);
        pair.settle();
        check(near(pair.there.left(), 25) && near(pair.host.left(), pair.there.left()), "both show the same");
        pair.question(50);
        pair.settle();
        check(pair.host.extras == 1 && near(pair.host.left(), pair.there.left()) && near(pair.there.left(), 95, 1), "also with extra time");
        pair.question(100);
        pair.settle();
        check(pair.there.up && pair.host.clock.shows(true).up && pair.host.ups == 1 && pair.host.away == 0, "and both know when the time is up");
        for (int i = 0; i < 4; ++i) pair.question(50);    // an arcade game on a slow computer
        pair.settle();
        check(pair.host.away == 0, "the computer there may take its time");
        pair.question(65);
        check(pair.host.away > 0, "but not for ever");
    }
    // Players who keep to the limit are never removed, whatever they do and however slow the line is.
    std::mt19937 random(1);
    const auto upTo = [&](int most) { return static_cast<int>(random() % static_cast<unsigned>(most + 1)); };
    for (int match = 0; match < 300; ++match) {
        const Rules rules{std::array{10, 30, 60, 120}[static_cast<std::size_t>(upTo(3))], std::array{0, 60, 180}[static_cast<std::size_t>(upTo(2))], 2 + 2 * upTo(3)};
        Pair pair(rules, upTo(80) / 8.0);
        for (std::uint32_t turn = 0; turn < 24; turn += 4) {
            pair.begins(turn, 0);
            for (int i = upTo(5); i >= 0; --i) pair.question(pair.there.up ? upTo(20) : upTo(upTo(3) ? 15 : 200));
            pair.settle();
            check(near(pair.host.left(), pair.there.left(), 0.5), "both show the same at the end of a turn: " + std::to_string(pair.host.left()) + " and " + std::to_string(pair.there.left()));
            check(pair.host.extras == pair.there.extras && pair.host.ups == pair.there.ups && pair.host.clock.saved(0) == pair.there.clock.saved(0), "both know the same, delay " + std::to_string(pair.delay));
            for (int seat = 1; seat < 4; ++seat) pair.begins(turn + static_cast<std::uint32_t>(seat), seat);
        }
        if (pair.host.away != 0) check(false, "an honest player was removed, limit " + std::to_string(rules.seconds) + ", delay " + std::to_string(pair.delay));
        if (failures > 10) return;
    }
    // A changed copy that goes on saying that there is time.
    {
        Pair pair({60, 0, 4}, 0.5, true);
        pair.begins(0, 0);
        for (int i = 0; i < 9; ++i) pair.question(15);
        check(pair.host.away == 0, "the host is patient for twice the limit");
        for (int i = 0; i < 3; ++i) pair.question(15);
        check(pair.host.away > 0, "then it removes the player");
    }
    {
        Table host({60, 0, 4});
        host.begins(0, 0);
        host.wait(20, 0, 0, Plays::Elsewhere);
        host.clock.took(0, {false, 400, false}, host);
        host.wait(5, 0, 0, Plays::Elsewhere);
        host.clock.took(0, {false, 600, false}, host);
        check(near(host.left(), 40), "nobody gets time back by saying so");
    }
    // One that uses extra time it doesn't have gets none.
    {
        Table host({30, 60, 4});
        host.begins(0, 0);
        host.clock.extends(0, 0, 0);
        host.step(0, 0, Plays::Elsewhere);
        for (int i = 1; i < 4; ++i) host.begins(static_cast<std::uint32_t>(i), i);
        host.begins(4, 0);
        host.clock.extends(0, 4, 0);
        host.step(0, 0, Plays::Elsewhere);
        check(host.extras == 1 && near(host.left(), 30), "extra time that isn't there doesn't count");
        host.clock.took(0, {false, 60000, true}, host);
        check(host.left() <= 30, "nor does a decision that says so");
        host.wait(61, 0, 0, Plays::Elsewhere);
        check(host.away > 0, "and who goes on for 30 seconds longer is removed");
    }
}
} // namespace

int main() {
    OneComputer();
    Answers();
    ArcadeGames();
    ExtraTime();
    TwoComputers();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
