#include "boardfile/check.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>

#include "boardfile/io.h"
#include "check_ways.h"

namespace boardfile {
namespace {

// Types that take the player somewhere by other means than their waypoints.
bool movesPlayer(SquareType t) {
    return (t >= SquareType::Switch && t <= SquareType::BackStreetE) ||
           (t >= SquareType::OneWayAlleyDoorA && t <= SquareType::LiftEnd) ||
           t == SquareType::Event;
}

bool isBackStreet(SquareType t) {
    return t >= SquareType::BackStreetA && t <= SquareType::BackStreetE;
}

bool isAlleyDoor(SquareType t) {
    return t >= SquareType::OneWayAlleyDoorA && t <= SquareType::OneWayAlleyDoorD;
}

std::string num(std::size_t n) { return std::to_string(n); }
std::string num(int n) { return std::to_string(n); }

std::string districtName(int d) { return std::string("District ") + static_cast<char>('A' + d); }

class Checker {
public:
    Checker(const std::vector<Board>& layouts, const Limits& limits, RuleSet rules)
        : layouts_(layouts), limits_(limits), rules_(rules) {}

    std::vector<Issue> run() {
        if (layouts_.empty()) {
            add(Severity::Error, IssueCode::NoLayouts, -1, "The board has no layouts.");
            return std::move(issues_);
        }
        checkLayoutsTogether();
        for (layout_ = 0; layout_ < static_cast<int>(layouts_.size()); ++layout_) checkLayout();
        checkWays(layouts_, limits_, issues_);
        return std::move(issues_);
    }

private:
    void add(Severity sev, IssueCode code, int square, std::string message) {
        issues_.push_back({sev, code, layout_, square, std::move(message)});
    }

    void checkLayoutsTogether() {
        std::size_t bytes = 0;
        int longestCycle = 0; // 0 if there is no switch
        for (const Board& b : layouts_) {
            bytes += gameDataSize(b.squares.size());
            for (const Square& s : b.squares) {
                if (s.type == SquareType::Switch)
                    longestCycle = std::max(longestCycle, switchCycleLength(s.param, limits_));
            }
        }
        if (layouts_.size() > limits_.layouts) {
            add(Severity::Error, IssueCode::TooManyLayouts, -1,
                "The board has " + num(layouts_.size()) + " layouts. The game supports " +
                    num(limits_.layouts) + ".");
        }
        if (bytes > limits_.layoutBytes) {
            add(Severity::Error, IssueCode::LayoutsTooLarge, -1,
                "The layouts need " + num(bytes) + " bytes. The game has room for " +
                    num(limits_.layoutBytes) + ".");
        }
        const int layoutCount = static_cast<int>(layouts_.size());
        if (layoutCount > 1 && longestCycle == 0) {
            add(Severity::Warning, IssueCode::NoSwitch, -1,
                "The board has several layouts but no switch square to change between them.");
        } else if (layoutCount > 1 && longestCycle < layoutCount) {
            add(Severity::Warning, IssueCode::LayoutNeverUsed, -1,
                "The board has " + num(layoutCount) + " layouts, but its switches only cycle "
                "through " + num(longestCycle) + " in this game.");
        }
        const Board& first = layouts_.front();
        for (layout_ = 1; layout_ < static_cast<int>(layouts_.size()); ++layout_) {
            const Board& b = layouts_[layout_];
            if (b.squares.size() != first.squares.size()) {
                add(Severity::Error, IssueCode::LayoutSquareCountDiffers, -1,
                    "This layout has " + num(b.squares.size()) + " squares, but the first has " +
                        num(first.squares.size()) + ". They must match.");
            }
            if (b.initialCash != first.initialCash || b.targetAmount != first.targetAmount ||
                b.baseSalary != first.baseSalary || b.salaryIncrement != first.salaryIncrement ||
                b.maxDiceRoll != first.maxDiceRoll || b.loopMode != first.loopMode) {
                add(Severity::Info, IssueCode::LayoutSettingsIgnored, -1,
                    "This layout's money, dice or looping settings differ from the first "
                    "layout's. The game only uses the first layout's.");
            }
        }
        layout_ = -1;
    }

    void checkLayout() {
        const Board& b = layouts_[layout_];
        if (b.squares.size() > limits_.squares) {
            add(Severity::Error, IssueCode::TooManySquares, -1,
                "The board has " + num(b.squares.size()) + " squares. The limit is " +
                    num(limits_.squares) + ".");
        }
        if (b.squares.size() < 3) {
            add(Severity::Error, IssueCode::TooFewSquares, -1,
                "The board needs at least 3 squares.");
        }
        if (layout_ == 0) checkFirstLayout(b);
        findStuck(b);
        for (std::size_t i = 0; i < b.squares.size(); ++i) {
            checkSquare(b, static_cast<int>(i));
        }
        checkDistricts(b);
    }

    // Finds the squares where a player can get to and then has no way on. Follows every way from the start, and from
    // the squares that a warp, door or lift leads to. Like the game: someone who came from nowhere that the square
    // knows may go in every direction.
    void findStuck(const Board& b) {
        stuck_.clear();
        std::set<std::pair<int, int>> arrivals;    // the square, and the one before it
        const int count = static_cast<int>(b.squares.size());
        std::vector<std::pair<int, int>> open;
        const auto visit = [&](int square, int from) {
            if (square < count && arrivals.insert({square, from}).second) open.push_back({square, from});
        };
        visit(0, kNoSquare);
        for (const Square& s : b.squares) {
            if (movesPlayer(s.type) && s.type != SquareType::Switch && s.type != SquareType::Event)
                visit(s.param, kNoSquare);
        }
        while (!open.empty()) {
            const auto [square, from] = open.back();
            open.pop_back();
            const auto& waypoints = b.squares[square].waypoints;
            const auto known = std::find_if(waypoints.begin(), waypoints.end(), [from = from](const Waypoint& w) {
                return from != kNoSquare && w.entry == from;
            });
            bool goesOn = false;
            for (auto w = waypoints.begin(); w != waypoints.end(); ++w) {
                if (w->entry == kNoSquare || (known != waypoints.end() && w != known)) continue;
                for (std::uint8_t d : w->destinations) {
                    if (d == kNoSquare) continue;
                    goesOn = true;
                    visit(d, square);
                }
            }
            if (!goesOn) stuck_.insert(square);
        }
    }

    void checkFirstLayout(const Board& b) {
        if (b.maxDiceRoll < 4 || b.maxDiceRoll > 9) {
            add(Severity::Error, IssueCode::BadDiceRoll, -1,
                "The highest dice roll is " + num(int{b.maxDiceRoll}) +
                    ". It must be from 4 to 9.");
        }
        checkAmount(b.initialCash, "starting cash", -1);
        checkAmount(b.targetAmount, "target amount", -1);
        checkAmount(b.baseSalary, "base salary", -1);
        checkAmount(b.salaryIncrement, "salary increase", -1);
        if (b.loopMode > LoopMode::Vertical) {
            add(Severity::Error, IssueCode::BadLoopMode, -1, "The looping mode is not valid.");
        }
        if (b.squares.empty()) return;
        checkShops(b);
        const bool hasBank = std::any_of(b.squares.begin(), b.squares.end(), [](const Square& s) {
            return s.type == SquareType::Bank;
        });
        if (!hasBank) {
            add(Severity::Warning, IssueCode::NoBank, -1, "The board has no bank.");
        } else if (b.squares[0].type != SquareType::Bank) {
            add(Severity::Warning, IssueCode::StartIsNotBank, 0,
                "Square 0 is where players start, and it is not a bank.");
        }
    }

    // The game reads amounts as signed 16-bit numbers.
    void checkAmount(int amount, const std::string& what, int square) {
        if (amount > 32767) {
            add(Severity::Error, IssueCode::AmountTooLarge, square,
                "The " + what + " is " + num(amount) + ". Above 32767, the game reads it as "
                "a negative number.");
        }
    }

    void checkSquare(const Board& b, int i) {
        const Square& s = b.squares[i];
        const int count = static_cast<int>(b.squares.size());
        const std::string name = "Square " + num(i);

        checkType(s, i, name);
        if (s.type == SquareType::Property) {
            checkAmount(s.value, "shop value", i);
            checkAmount(s.price, "shop price", i);
        }
        if (s.type == SquareType::Switch) {
            const int cycle = switchCycleLength(s.param, limits_);
            if (cycle > static_cast<int>(layouts_.size())) {
                add(Severity::Error, IssueCode::SwitchCycleTooLong, i,
                    name + " is a switch that cycles through " + num(cycle) +
                        " layouts, but the board has " + num(layouts_.size()) + ".");
            }
        }
        // The game takes whatever follows its squares in memory for the one that is missing.
        if ((isBackStreet(s.type) || isAlleyDoor(s.type)) && s.param >= count) {
            add(Severity::Warning, IssueCode::BadWarpTarget, i,
                name + " leads to square " + num(int{s.param}) + ", which does not exist.");
        } else if ((isBackStreet(s.type) || isAlleyDoor(s.type)) && s.param == i) {
            // Once for all layouts, which often repeat it.
            if (std::none_of(issues_.begin(), issues_.end(), [i](const Issue& other) {
                    return other.code == IssueCode::WarpToItself && other.square == i;
                }))
                add(Severity::Warning, IssueCode::WarpToItself, i, name + " leads to itself.");
        }
        if (s.type == SquareType::LiftStart || s.type == SquareType::Magmalice) {
            checkLift(b, i, name);
        }
        checkWaypoints(b, i, name);
    }

    void checkType(const Square& s, int i, const std::string& name) {
        if (s.type == SquareType::Event) {
            if (!limits_.eventSquares) {
                add(Severity::Error, IssueCode::EventSquareUnsupported, i,
                    name + " is an event square, which the original game does not support.");
            }
            if (s.param < 1 || s.param > 128) {
                add(Severity::Error, IssueCode::BadVentureCard, i,
                    name + " uses venture card " + num(int{s.param}) +
                        ". It must be from 1 to 128.");
            } else if (rules_ == RuleSet::Easy && cardNeedsDistricts(s.param)) {
                // With 97 a player chooses the district, and the match often goes on.
                add(s.param == 97 ? Severity::Warning : Severity::Error, IssueCode::CardNeedsDistricts, i,
                    name + " uses venture card " + num(int{s.param}) +
                        ", which needs districts. Easy Rules have none, so it can stop the game.");
            }
        } else if (!squareTypeName(s.type)) {
            const int type = static_cast<int>(s.type);
            // The game's per-type tables end at 0x37.
            add(type > 0x37 ? Severity::Error : Severity::Warning, IssueCode::UnknownSquareType, i,
                name + " has type " + num(type) + ", which has no known use.");
        }
    }

    void checkLift(const Board& b, int i, const std::string& name) {
        const Square& s = b.squares[i];
        bool ok = false;
        if (s.param < b.squares.size()) {
            const SquareType target = b.squares[s.param].type;
            ok = s.type == SquareType::LiftStart
                     ? target == SquareType::Magmalice || target == SquareType::LiftEnd
                     : target == SquareType::LiftStart;
        }
        if (!ok) {
            add(Severity::Error, IssueCode::BadLiftTarget, i,
                name + (s.type == SquareType::LiftStart
                            ? " must lead to a lift end or Magmalice square."
                            : " must lead back to a lift start."));
        }
    }

    void checkWaypoints(const Board& b, int i, const std::string& name) {
        const Square& s = b.squares[i];
        const std::size_t count = b.squares.size();
        std::set<int> entries;
        std::set<int> destinations;
        std::set<int> linked;
        bool duplicate = false;
        bool unused = false;
        bool deadEnd = false;
        for (const Waypoint& w : s.waypoints) {
            bool hasDestination = false;
            for (std::uint8_t d : w.destinations) {
                if (d == kNoSquare) continue;
                hasDestination = true;
                linked.insert(d);
                if (w.entry != kNoSquare) destinations.insert(d);
            }
            if (w.entry == kNoSquare) {
                unused |= hasDestination;
                continue;
            }
            linked.insert(w.entry);
            duplicate |= !entries.insert(w.entry).second;
            deadEnd |= !hasDestination;
        }
        for (int other : linked) {
            if (other >= static_cast<int>(count)) {
                add(Severity::Error, IssueCode::MissingSquare, i,
                    name + " connects to square " + num(other) + ", which does not exist.");
                continue;
            }
            // Neighboring squares are 64 units apart. Looping boards also
            // connect across the edges, so distance says nothing there.
            const Square& o = b.squares[other];
            if (o.type == SquareType::OneWayAlleyEnd && destinations.count(other) &&
                !isAlleyDoor(s.type)) {
                add(Severity::Warning, IssueCode::EntersAlleyEnd, i,
                    name + " leads to square " + num(other) + ", which is the end of a one-way "
                           "alley. Players should only leave there.");
            }
            if (layouts_.front().loopMode == LoopMode::None &&
                (std::abs(s.x - o.x) > 96 || std::abs(s.y - o.y) > 96)) {
                add(Severity::Info, IssueCode::FarAway, i,
                    name + " connects to square " + num(other) + ", which is not next to it.");
            }
        }
        // The game collects these in a list of 4.
        if (destinations.size() > 4) {
            add(Severity::Error, IssueCode::TooManyDestinations, i,
                name + " leads to " + num(destinations.size()) +
                    " different squares. The limit is 4.");
        }
        if (entries.empty() && !movesPlayer(s.type)) {
            add(Severity::Warning, IssueCode::NoPaths, i, name + " has no paths.");
        }
        if (duplicate) {
            add(Severity::Warning, IssueCode::DuplicateEntry, i,
                name + " has two paths for arriving from the same square. The game only uses "
                       "the first.");
        }
        if (unused) {
            add(Severity::Warning, IssueCode::UnusedDestinations, i,
                name + " has destinations with no square to arrive from. The game ignores them.");
        }
        // The computer players plan their next move from where they stop. Without any way on, the game halts.
        if (stuck_.count(i) && !movesPlayer(s.type)) {
            add(Severity::Error, IssueCode::DeadEnd, i,
                name + " is a dead end: a player who gets there has nowhere to go next, which stops the game.");
        } else if (deadEnd) {
            add(movesPlayer(s.type) ? Severity::Info : Severity::Warning, IssueCode::DeadEnd, i,
                name + " can be entered in a way that leaves nowhere to go next.");
        }
    }

    // Computer players offer trades between two different districts that they pick at random (Standard Rules).
    // With one district the game looks for a second one forever; with none it reads random memory and can crash.
    void checkShops(const Board& b) {
        std::vector<bool> districts(256);
        bool any = false;
        for (const Square& s : b.squares) {
            if (!s.hasDistrict()) continue;
            any = true;
            districts[s.param] = true;
        }
        if (!any) {
            add(Severity::Error, IssueCode::NoShops, -1, "The board has no shops.");
        } else if (rules_ != RuleSet::Easy && std::count(districts.begin(), districts.end(), true) < 2) {
            add(Severity::Error, IssueCode::TooFewDistricts, -1,
                "All shops are in one district. Standard Rules need at least two districts.");
        }
    }

    void checkDistricts(const Board& b) {
        if (rules_ == RuleSet::Easy) return;
        std::vector<int> shops(static_cast<std::size_t>(std::max(0, limits_.districts)));
        int highest = -1;
        for (std::size_t i = 0; i < b.squares.size(); ++i) {
            const Square& s = b.squares[i];
            if (!s.hasDistrict()) continue;
            if (s.param >= limits_.districts) {
                add(Severity::Error, IssueCode::BadDistrict, static_cast<int>(i),
                    "Square " + num(i) + " is in district " + num(int{s.param}) +
                        ". The highest allowed number is " + num(limits_.districts - 1) + ".");
                continue;
            }
            ++shops[s.param];
            highest = std::max(highest, int{s.param});
        }
        for (int d = 0; d <= highest; ++d) {
            if (shops[d] == 0) {
                add(Severity::Warning, IssueCode::EmptyDistrict, -1,
                    districtName(d) + " has no shops, but later districts do.");
            } else if (shops[d] < limits_.minShopsPerDistrict) {
                add(Severity::Error, IssueCode::TooFewShops, -1,
                    districtName(d) + " has " + num(shops[d]) + " shops. The minimum is " +
                        num(limits_.minShopsPerDistrict) + ".");
            } else if (shops[d] > limits_.maxShopsPerDistrict) {
                add(Severity::Error, IssueCode::TooManyShops, -1,
                    districtName(d) + " has " + num(shops[d]) + " shops. The limit is " +
                        num(limits_.maxShopsPerDistrict) + ".");
            } else if (shops[d] > limits_.shownShopsPerDistrict) {
                add(Severity::Warning, IssueCode::ShopsNotShown, -1,
                    districtName(d) + " has " + num(shops[d]) + " shops, but the game's district "
                    "screen only shows " + num(limits_.shownShopsPerDistrict) + ".");
            }
        }
    }

    const std::vector<Board>& layouts_;
    const Limits limits_;
    const RuleSet rules_;
    int layout_ = -1;
    std::set<int> stuck_;
    std::vector<Issue> issues_;
};

} // namespace

Limits Limits::csmm() {
    Limits l;
    l.minShopsPerDistrict = 1;
    l.layouts = 255; // a switch's number is one byte
    l.layoutBytes = 0x40000;
    l.eventSquares = true;
    l.anySwitchCycle = true;
    return l;
}

Limits Limits::withBigBoardFixes() const {
    Limits l = *this;
    l.squares = 128;
    l.maxShopsPerDistrict = 8;
    l.shownShopsPerDistrict = 8;
    return l;
}

int switchCycleLength(int param, const Limits& limits) {
    if (limits.anySwitchCycle) return param == 0 ? 2 : param;
    return param == 4 ? 4 : 2;
}

std::vector<Issue> checkBoard(const std::vector<Board>& layouts, const Limits& limits,
                              RuleSet rules) {
    return Checker(layouts, limits, rules).run();
}

std::vector<Issue> checkBoard(const Board& board, const Limits& limits, RuleSet rules) {
    return checkBoard(std::vector<Board>{board}, limits, rules);
}

bool hasErrors(const std::vector<Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(),
                       [](const Issue& i) { return i.severity == Severity::Error; });
}

const char* issueCodeName(IssueCode code) {
    switch (code) {
#define X(name) case IssueCode::name: return #name;
    X(NoLayouts) X(TooManyLayouts) X(LayoutsTooLarge) X(LayoutSquareCountDiffers)
    X(LayoutSettingsIgnored) X(NoSwitch) X(LayoutNeverUsed) X(TooFewSquares) X(TooManySquares) X(BadDiceRoll)
    X(AmountTooLarge) X(BadLoopMode) X(UnknownSquareType) X(EventSquareUnsupported)
    X(BadVentureCard) X(NoBank) X(StartIsNotBank) X(BadDistrict) X(EmptyDistrict) X(TooFewShops)
    X(TooManyShops) X(ShopsNotShown) X(MissingSquare) X(TooManyDestinations) X(DuplicateEntry)
    X(UnusedDestinations) X(DeadEnd) X(NoPaths)
    X(EntersAlleyEnd) X(FarAway) X(BadWarpTarget) X(BadLiftTarget)
    X(SwitchCycleTooLong) X(NoShops) X(TooFewDistricts)
    X(WarpToItself) X(CardNeedsDistricts) X(CardNeedsSquare) X(Stranded) X(OutOfReach) X(BankOutOfReach) X(NoWayBack) X(MissingSuit)
    X(LowTarget) X(HighTarget) X(LiftBackground)
#undef X
    }
    return "Unknown";
}

} // namespace boardfile
