// Walks through the whole board, across all of its layouts, as the players of a match could: from square 0, along the
// paths, through warps, lifts and cannons, with a switch from one layout to the next, and with the cards of event squares.
//
// The cards of venture squares can also move players. That is not counted: nobody can be sure to draw one.
#include "check_ways.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>

#include "cards.h"

namespace boardfile {
namespace {

std::string num(std::size_t n) { return std::to_string(n); }

// Stopping here takes the player to the square in `param`.
bool leadsElsewhere(SquareType t) {
    return (t >= SquareType::BackStreetA && t <= SquareType::BackStreetE) ||
           (t >= SquareType::OneWayAlleyDoorA && t <= SquareType::OneWayAlleyDoorD) ||
           t == SquareType::LiftStart || t == SquareType::Magmalice;
}

// Nobody ends a turn here: it moves the player, or, at the end of a one-way alley, doesn't count as a step.
bool nobodyStays(const Square& s) {
    return leadsElsewhere(s.type) || s.type == SquareType::Cannon || s.type == SquareType::OneWayAlleyEnd ||
           (s.type == SquareType::Event && cardAlwaysMoves(s.param));
}

bool hasWayOn(const Square& s) {
    return std::any_of(s.waypoints.begin(), s.waypoints.end(), [](const Waypoint& w) {
        return w.entry != kNoSquare && std::any_of(w.destinations.begin(), w.destinations.end(),
                                                   [](std::uint8_t d) { return d != kNoSquare; });
    });
}

// "Square 3", "Squares 3 and 4", "Squares 3, 4, 5 and 20 more"
std::string list(const std::vector<int>& squares) {
    constexpr std::size_t kMost = 6;
    std::string text = squares.size() == 1 ? "Square " : "Squares ";
    const std::size_t shown = squares.size() <= kMost ? squares.size() : kMost - 1;
    for (std::size_t i = 0; i < shown; ++i) {
        if (i > 0) text += i + 1 == squares.size() ? " and " : ", ";
        text += num(static_cast<std::size_t>(squares[i]));
    }
    if (shown < squares.size()) text += " and " + num(squares.size() - shown) + " more";
    return text;
}

class Walk {
public:
    Walk(const std::vector<Board>& layouts, const Limits& limits, std::vector<Issue>& issues)
        : layouts_(layouts), limits_(limits), issues_(issues), count_(static_cast<int>(layouts.front().squares.size())),
          perLayout_(count_ * (count_ + 1)), number_(layouts.size() * perLayout_, -1), byLayout_(layouts.size()),
          next_(layouts.size()) {}

    void run() {
        go();
        checkStranded();
        checkReach();
        checkBank();
        checkSuits();
    }

private:
    // A player on `square` who came from `from`, or from no neighbor (count_), while the board has this layout.
    struct State {
        int layout, square, from;
    };

    const Square& at(const State& s) const { return layouts_[s.layout].squares[s.square]; }

    void visit(State to, int before) {
        if (to.square >= count_) return;
        int& number = number_[to.layout * perLayout_ + to.square * (count_ + 1) + to.from];
        const bool isNew = number < 0;
        if (isNew) {
            number = static_cast<int>(states_.size());
            states_.push_back(to);
            before_.emplace_back();
            byLayout_[to.layout].push_back(number);
        }
        if (before >= 0) before_[number].push_back(before);
        // Whoever stands on the board while a switch turns it stays on their square.
        if (isNew)
            for (const int layout : next_[to.layout]) turned_.push_back({number, layout});
    }

    void go() {
        visit({0, 0, count_}, -1);
        for (std::size_t i = 0; i < states_.size() || !turned_.empty();) {
            if (!turned_.empty()) {
                const auto [number, layout] = turned_.back();
                turned_.pop_back();
                const State s = states_[number];
                visit({layout, s.square, s.from}, number);
                continue;
            }
            const int number = static_cast<int>(i++);
            const State s = states_[number];
            const Square& square = at(s);
            const auto known = std::find_if(square.waypoints.begin(), square.waypoints.end(), [&](const Waypoint& w) {
                return w.entry != kNoSquare && w.entry == s.from;
            });
            for (auto w = square.waypoints.begin(); w != square.waypoints.end(); ++w) {
                if (w->entry == kNoSquare || (known != square.waypoints.end() && w != known)) continue;
                for (const std::uint8_t d : w->destinations)
                    if (d != kNoSquare) visit({s.layout, d, s.square}, number);
            }
            if (leadsElsewhere(square.type)) {
                visit({s.layout, square.param, count_}, number);
                if (square.type == SquareType::LiftStart || square.type == SquareType::Magmalice)
                    stepOff({s.layout, square.param, count_}, number);
            }
            if (square.type == SquareType::Event) {
                if (square.param == 1) visit({s.layout, s.square, count_}, number);    // this card lets the player turn around
                for (int to = 0; to < count_; ++to)
                    if (cardLeadsTo(square.param, layouts_[s.layout].squares[to].type)) visit({s.layout, to, count_}, number);
            }
            if (square.type == SquareType::Switch) turn(s.layout, square.param);
        }
    }

    // After a ride the player walks one more square: to the first that the ways of the ride's end name as where to come
    // from, except for the parts of other rides. A lift end keeps them, and so does lift mode 1.
    void stepOff(State end, int before) {
        if (end.square >= count_) return;
        const Square& square = at(end);
        if (square.type == SquareType::LiftEnd || square.liftMode == 1) return;
        for (const Waypoint& w : square.waypoints) {
            if (w.entry >= count_) continue;
            const SquareType type = layouts_[end.layout].squares[w.entry].type;
            if (type >= SquareType::Magmalice && type <= SquareType::LiftEnd) continue;
            return visit({end.layout, w.entry, end.square}, before);
        }
    }

    // A switch that players can get to in this layout.
    void turn(int layout, int param) {
        const int steps = std::min(switchCycleLength(param, limits_), static_cast<int>(layouts_.size()));
        const int to = (layout + 1) % steps;
        if (to == layout || !next_[layout].insert(to).second) return;
        for (const int number : byLayout_[layout]) turned_.push_back({number, to});
    }

    void add(Severity severity, IssueCode code, int layout, int square, std::string message) {
        issues_.push_back({severity, code, layout, square, std::move(message)});
    }

    // A square on which a player can stand with no way on at all. The game stops when it is their turn.
    void checkStranded() {
        std::set<std::pair<int, int>> done;
        for (const Issue& i : issues_)
            if (i.code == IssueCode::DeadEnd && i.severity == Severity::Error) done.insert({i.layout, i.square});
        for (const State& s : states_) {
            if (nobodyStays(at(s)) || hasWayOn(at(s)) || !done.insert({s.layout, s.square}).second) continue;
            const std::string name = "Square " + num(s.square);
            add(Severity::Error, IssueCode::Stranded, s.layout, s.square,
                layouts_.size() == 1 ? name + " has no way on: a player who stops there can't move again, which stops the game."
                                     : name + " has no way on in layout " + num(s.layout + 1) +
                                           ": a player who is there when a switch turns the board can't move again, which "
                                           "stops the game.");
        }
    }

    void checkReach() {
        std::vector<bool> reached(count_);
        for (const State& s : states_) reached[s.square] = true;
        std::vector<int> missed;
        for (int i = 0; i < count_; ++i) {
            // Those without any path are reported on their own.
            const bool paths = std::any_of(layouts_.begin(), layouts_.end(),
                                           [&](const Board& b) { return hasWayOn(b.squares[i]); });
            if (!reached[i] && paths) missed.push_back(i);
        }
        if (missed.empty()) return;
        add(Severity::Warning, IssueCode::OutOfReach, -1, missed.front(),
            list(missed) + " can't be reached: no way from the start leads there.");
    }

    void checkBank() {
        std::vector<bool> home(states_.size());
        std::vector<int> open;
        for (std::size_t i = 0; i < states_.size(); ++i) {
            if (at(states_[i]).type != SquareType::Bank) continue;
            home[i] = true;
            open.push_back(static_cast<int>(i));
        }
        if (open.empty()) {
            const auto bank = std::find_if(layouts_.begin(), layouts_.end(), [](const Board& b) { return bankOf(b) >= 0; });
            if (bank != layouts_.end()) {    // without any, that is already reported
                add(Severity::Warning, IssueCode::BankOutOfReach, static_cast<int>(bank - layouts_.begin()), bankOf(*bank),
                    "Players can't get to the bank, so nobody can win by reaching the target or be promoted.");
            }
            return;
        }
        std::vector<bool> shot(layouts_.size());    // the layouts whose cannons are done
        while (!open.empty()) {
            const int number = open.back();
            open.pop_back();
            const auto found = [&](int before) {
                if (home[before]) return;
                home[before] = true;
                open.push_back(before);
            };
            for (const int before : before_[number]) found(before);
            // A cannon takes a player to where another one is, so to anywhere.
            const int layout = states_[number].layout;
            if (shot[layout]) continue;
            shot[layout] = true;
            for (const int other : byLayout_[layout])
                if (at(states_[other]).type == SquareType::Cannon) found(other);
        }
        std::set<int> lost, fine;
        for (std::size_t i = 0; i < states_.size(); ++i) (home[i] ? fine : lost).insert(states_[i].square);
        if (lost.empty()) return;
        // On the way there, it can depend on where a player came from. Name the squares where it doesn't, if there are any.
        std::set<int> always;
        std::set_difference(lost.begin(), lost.end(), fine.begin(), fine.end(), std::inserter(always, always.end()));
        if (!always.empty()) lost.swap(always);
        add(Severity::Warning, IssueCode::NoWayBack, -1, *lost.begin(),
            list({lost.begin(), lost.end()}) + (lost.size() == 1 ? " has" : " have") +
                " no way back to the bank for a player who gets there" + (layouts_.size() > 1 ? " in some layouts" : "") +
                ". Without the bank, they can't win by reaching the target or be promoted.");
    }

    static int bankOf(const Board& b) {
        for (std::size_t i = 0; i < b.squares.size(); ++i)
            if (b.squares[i].type == SquareType::Bank) return static_cast<int>(i);
        return -1;
    }

    void checkSuits() {
        std::array<bool, 4> has{};
        for (const State& s : states_) {
            const SquareType t = at(s).type;
            if (t >= SquareType::ChangeOfSuitSpade && t <= SquareType::ChangeOfSuitClub) return;    // it becomes each of them
            if (t >= SquareType::Spade && t <= SquareType::Club)
                has[static_cast<std::size_t>(t) - static_cast<std::size_t>(SquareType::Spade)] = true;
        }
        constexpr const char* kNames[] = {"spade", "heart", "diamond", "club"};
        std::vector<std::string> missing;
        for (std::size_t i = 0; i < has.size(); ++i)
            if (!has[i]) missing.push_back(kNames[i]);
        if (missing.empty()) return;
        std::string names;
        for (std::size_t i = 0; i < missing.size(); ++i)
            names += (i == 0 ? "" : i + 1 == missing.size() ? " or " : ", ") + missing[i];
        add(Severity::Warning, IssueCode::MissingSuit, -1, -1,
            "There is no " + names + " square that players can get to. A promotion needs all four suits.");
    }

    const std::vector<Board>& layouts_;
    const Limits& limits_;
    std::vector<Issue>& issues_;
    const int count_;
    const int perLayout_;
    std::vector<int> number_;    // of each possible state in states_, or -1
    std::vector<State> states_;
    std::vector<std::vector<int>> before_;    // the states that lead to each one
    std::vector<std::vector<int>> byLayout_;
    std::vector<std::set<int>> next_;    // the layouts that a switch can turn each one to
    struct Turned { int number, layout; };
    std::vector<Turned> turned_;    // still to follow
};

} // namespace

void checkWays(const std::vector<Board>& layouts, const Limits& limits, std::vector<Issue>& issues) {
    // Boards beyond these limits are refused anyway, and could take very long.
    if (layouts.empty() || layouts.size() > 255) return;
    const std::size_t count = layouts.front().squares.size();
    if (count == 0 || count > limits.squares || count >= kNoSquare) return;
    for (const Board& b : layouts)
        if (b.squares.size() != count) return;
    Walk(layouts, limits, issues).run();
}

} // namespace boardfile
