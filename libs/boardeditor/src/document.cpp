#include "boardeditor/document.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "boardfile/autopath.h"
#include "boardfile/edit.h"
#include "boardfile/shops.h"

namespace boardeditor {

using boardfile::Board;
using boardfile::kNoSquare;
using boardfile::Square;
using boardfile::SquareType;
using boardfile::Waypoint;

namespace {

constexpr std::size_t kHistory = 200;

bool contains(const std::vector<int>& list, int v) {
    return std::find(list.begin(), list.end(), v) != list.end();
}

std::vector<int> entries(const Square& s) {
    std::vector<int> out;
    for (const Waypoint& w : s.waypoints) {
        if (w.entry != kNoSquare) out.push_back(w.entry);
    }
    return out;
}

std::vector<int> exitsOf(const Square& s) {
    std::vector<int> out;
    for (const Waypoint& w : s.waypoints) {
        if (w.entry == kNoSquare) continue;
        for (std::uint8_t d : w.destinations) {
            if (d != kNoSquare && !contains(out, d)) out.push_back(d);
        }
    }
    return out;
}

Waypoint* findEntry(Square& s, int entry) {
    for (Waypoint& w : s.waypoints) {
        if (w.entry == entry && entry != kNoSquare) return &w;
    }
    return nullptr;
}

bool leads(const Waypoint& w, int to) {
    return std::find(w.destinations.begin(), w.destinations.end(), to) != w.destinations.end();
}

void addDestination(Waypoint& w, int to) {
    if (w.entry == to || leads(w, to)) return;
    for (std::uint8_t& d : w.destinations) {
        if (d == kNoSquare) {
            d = static_cast<std::uint8_t>(to);
            break;
        }
    }
    std::sort(w.destinations.begin(), w.destinations.end());
}

void removeDestination(Waypoint& w, int to) {
    std::replace(w.destinations.begin(), w.destinations.end(), static_cast<std::uint8_t>(to),
                 kNoSquare);
    std::sort(w.destinations.begin(), w.destinations.end());
}

void sortEntries(Square& s) {
    std::stable_sort(s.waypoints.begin(), s.waypoints.end(),
                     [](const Waypoint& a, const Waypoint& b) { return a.entry < b.entry; });
}

// Players may arrive from `entry`, and go on anywhere the square leads.
void addEntry(Square& s, int entry) {
    if (findEntry(s, entry)) return;
    const std::vector<int> out = exitsOf(s);
    for (Waypoint& w : s.waypoints) {
        if (w.entry != kNoSquare) continue;
        w = {};
        w.entry = static_cast<std::uint8_t>(entry);
        for (int to : out) addDestination(w, to);
        break;
    }
    sortEntries(s);
}

void removeEntry(Square& s, int entry) {
    if (Waypoint* w = findEntry(s, entry)) *w = {};
    sortEntries(s);
}

void addExit(Square& s, int to) {
    for (Waypoint& w : s.waypoints) {
        if (w.entry != kNoSquare) addDestination(w, to);
    }
}

void removeExit(Square& s, int to) {
    for (Waypoint& w : s.waypoints) removeDestination(w, to);
}

// The same paths may be listed in another order.
std::set<std::pair<int, std::set<int>>> pathSet(const Square& s) {
    std::set<std::pair<int, std::set<int>>> out;
    for (const Waypoint& w : s.waypoints) {
        if (w.entry == kNoSquare) continue;
        std::set<int> to(w.destinations.begin(), w.destinations.end());
        to.erase(kNoSquare);
        out.insert({w.entry, to});
    }
    return out;
}

bool samePaths(const Square& a, const Square& b) { return pathSet(a) == pathSet(b); }

Board automatic(const Board& board) {
    Board b = board;
    boardfile::autopath(b);
    return b;
}

// Which squares someone gave other paths than the automatic ones.
std::vector<char> customPaths(const Board& board) {
    const Board b = automatic(board);
    std::vector<char> custom;
    for (std::size_t i = 0; i < b.squares.size(); ++i)
        custom.push_back(!samePaths(board.squares[i], b.squares[i]));
    return custom;
}

// Links the squares again after something moved. Squares with custom paths only
// gain and lose the neighbors that came and went. `before` must have the same
// square numbers as `board`; it may have fewer squares.
void relink(Board& board, const Board& before) {
    const std::vector<char> custom = customPaths(before);
    const Board was = automatic(before);
    const Board now = automatic(board);
    for (std::size_t i = 0; i < board.squares.size(); ++i) {
        Square& s = board.squares[i];
        if (i >= custom.size() || !custom[i]) {
            // Paths that stay the same keep the order they were saved in.
            if (!samePaths(s, now.squares[i])) s.waypoints = now.squares[i].waypoints;
            continue;
        }
        const Square& a = was.squares[i];
        const Square& b = now.squares[i];
        for (int n : exitsOf(a))
            if (!contains(exitsOf(b), n)) removeExit(s, n);
        for (int n : entries(a))
            if (!contains(entries(b), n)) removeEntry(s, n);
        for (int n : entries(b))
            if (!contains(entries(a), n)) addEntry(s, n);
        for (int n : exitsOf(b))
            if (!contains(exitsOf(a), n)) addExit(s, n);
    }
}

} // namespace

bool operator==(const State& a, const State& b) {
    return a.layouts == b.layouts &&
           boardfile::writeSettings(a.settings) == boardfile::writeSettings(b.settings);
}

int usualPrice(int value) {
    const double x = value;
    return std::max(0, static_cast<int>(std::lround(x * (0.2 - 0.15 * std::pow(0.2, x / 200)))));
}

std::vector<int> exits(const Board& board, int square) { return exitsOf(board.squares[square]); }

bool isLinked(const Board& board, int from, int to) {
    return contains(exitsOf(board.squares[from]), to) ||
           contains(entries(board.squares[to]), from);
}

Document::Document() {
    boardfile::BoardSettings& s = state_.settings;
    s.name["en"] = "New board";
    s.description["en"] = "";
    s.initialCash = 1500;
    s.targetAmount = 10000;
    s.baseSalary = 250;
    s.salaryIncrement = 150;
    s.maxDiceRoll = 6;
    s.background = "bg001";
    s.tour.opponents = {"Mario", "Luigi", "Peach"};
    Board board;
    Square bank;
    bank.type = SquareType::Bank;
    board.squares.push_back(bank);
    state_.layouts.push_back(board);
    saved_ = state_;
}

void Document::changed() { checked_ = false; }

void Document::commit(const std::string& name, State before) {
    changed();
    if (before == state_) return;
    redo_.clear();
    if (!name.empty() && name == step_ && !undo_.empty()) return;
    step_ = name;
    undo_.push_back(std::move(before));
    if (undo_.size() > kHistory) undo_.erase(undo_.begin());
}

void Document::change(const std::string& name, const std::function<void(State&)>& edit) {
    State before = state_;
    edit(state_);
    commit(name, std::move(before));
}

void Document::setLayout(int layout) {
    layout_ = std::clamp(layout, 0, static_cast<int>(state_.layouts.size()) - 1);
}

void Document::addLayout() {
    endStep();
    change("", [&](State& s) { s.layouts.insert(s.layouts.begin() + layout_ + 1, board()); });
    ++layout_;
}

void Document::removeLayout() {
    if (state_.layouts.size() < 2) return;
    endStep();
    change("", [&](State& s) { s.layouts.erase(s.layouts.begin() + layout_); });
    setLayout(layout_);
}

int Document::add(SquareType type, int x, int y) {
    if (count() >= 128) return -1; // the board's data can't hold more
    endStep();
    change("", [&](State& s) {
        Square sq;
        sq.type = type;
        sq.x = static_cast<std::int16_t>(x);
        sq.y = static_cast<std::int16_t>(y);
        if (type == SquareType::Property) {
            sq.value = 200;
            sq.price = static_cast<std::uint16_t>(usualPrice(sq.value));
            // Go on with the district that was used last.
            for (const Square& other : board().squares)
                if (other.hasDistrict()) sq.param = other.param;
        }
        if (type == SquareType::Event) sq.param = 1;
        for (Board& b : s.layouts) {
            const Board before = b;
            b.squares.push_back(sq);
            relink(b, before);
        }
    });
    return count() - 1;
}

void Document::remove(const std::vector<int>& squares) {
    if (squares.empty()) return;
    endStep();
    change("", [&](State& s) {
        std::vector<int> all;
        for (int i : squares)
            if (static_cast<int>(all.size()) + 1 < count()) all.push_back(i); // keep one
        // Links are worked out as if the squares had moved out of reach, so that
        // custom paths know what they lost.
        for (Board& b : s.layouts) {
            const Board before = b;
            for (std::size_t n = 0; n < all.size(); ++n) {
                b.squares[all[n]].x = static_cast<std::int16_t>(-32000 + 200 * n);
                b.squares[all[n]].y = 32000;
                b.squares[all[n]].waypoints.fill({});
            }
            relink(b, before);
        }
        boardfile::removeSquares(s.layouts, all);
    });
}

std::vector<int> Document::duplicate(const std::vector<int>& squares, int dx, int dy) {
    std::vector<int> added;
    if (squares.empty() || count() + squares.size() > 128) return added;
    endStep();
    const int first = count();
    change("", [&](State& s) {
        for (Board& b : s.layouts) {
            const Board before = b;
            for (int i : squares) {
                Square sq = b.squares[i];
                sq.x = static_cast<std::int16_t>(sq.x + dx);
                sq.y = static_cast<std::int16_t>(sq.y + dy);
                // A warp or lift inside the copy leads to the copy's other end.
                if (boardfile::paramIsSquare(sq.type)) {
                    const auto at = std::find(squares.begin(), squares.end(), int{sq.param});
                    if (at != squares.end())
                        sq.param = static_cast<std::uint8_t>(first + (at - squares.begin()));
                }
                b.squares.push_back(sq);
            }
            relink(b, before);
        }
    });
    for (std::size_t i = 0; i < squares.size(); ++i) added.push_back(first + static_cast<int>(i));
    return added;
}

void Document::setType(const std::vector<int>& squares, SquareType type) {
    endStep();
    change("", [&](State& s) {
        for (Board& b : s.layouts) {
            const Board before = b;
            for (int i : squares) {
                Square& sq = b.squares[i];
                if (sq.type == type) continue;
                const bool district = sq.hasDistrict();
                sq.type = type;
                if (!(district && sq.hasDistrict())) {
                    // The meaning of this number depends on the type.
                    sq.param = boardfile::paramIsSquare(type)       ? kNoSquare
                               : type == SquareType::Switch         ? 0
                               : type == SquareType::Event          ? 1
                                                                    : 0;
                }
                if (type == SquareType::Property && sq.value == 0) {
                    sq.value = 200;
                    sq.price = static_cast<std::uint16_t>(usualPrice(sq.value));
                }
            }
            relink(b, before);
        }
    });
}

void Document::setStart(int square) {
    endStep();
    change("", [&](State& s) { boardfile::renumberSquare(s.layouts, square, 0); });
}

void Document::beginMove(const std::vector<int>& squares) {
    endStep();
    moveStart_ = state_;
    moved_ = squares;
}

void Document::moveBy(int dx, int dy) {
    if (!moving()) return;
    state_ = moveStart_;
    Board& b = state_.layouts[layout_];
    for (int i : moved_) {
        const auto limit = [](int v) { return static_cast<std::int16_t>(std::clamp(v, -16000, 16000)); };
        b.squares[i].x = limit(b.squares[i].x + dx);
        b.squares[i].y = limit(b.squares[i].y + dy);
    }
    relink(b, moveStart_.layouts[layout_]);
    changed();
}

void Document::endMove() {
    if (!moving()) return;
    moved_.clear();
    commit("", std::move(moveStart_));
}

void Document::toggleLink(int from, int to, bool oneWay) {
    if (from == to) return;
    endStep();
    change("", [&](State& s) {
        Board& b = s.layouts[layout_];
        Square& x = b.squares[from];
        Square& y = b.squares[to];
        const bool linked = oneWay ? isLinked(b, from, to)
                                   : isLinked(b, from, to) || isLinked(b, to, from);
        if (linked) {
            removeExit(x, to);
            removeEntry(y, from);
            if (oneWay) return;
            removeExit(y, from);
            removeEntry(x, to);
            return;
        }
        if (!oneWay) {
            addEntry(x, to);
            addExit(y, from);
        }
        addEntry(y, from);
        addExit(x, to);
        if (!oneWay) addExit(y, from);
    });
}

bool Document::turnAllowed(int square, int entry, int exit) const {
    for (const Waypoint& w : this->square(square).waypoints)
        if (w.entry == entry && leads(w, exit)) return true;
    return false;
}

void Document::setTurn(int square, int entry, int exit, bool allowed) {
    endStep();
    change("", [&](State& s) {
        Waypoint* w = findEntry(s.layouts[layout_].squares[square], entry);
        if (!w) return;
        if (allowed) {
            addDestination(*w, exit);
        } else {
            removeDestination(*w, exit);
        }
    });
}

bool Document::hasCustomPaths(int square) const { return customPaths(board())[square] != 0; }

void Document::resetPaths(const std::vector<int>& squares) {
    if (squares.empty()) return;
    endStep();
    change("", [&](State& s) { boardfile::autopath(s.layouts[layout_], squares); });
}

void Document::assignShops() {
    endStep();
    change("", [&](State& s) {
        boardfile::assignShopModels(s.layouts[0]);
        for (Board& b : s.layouts)
            for (std::size_t i = 0; i < b.squares.size(); ++i)
                b.squares[i].shopModel = s.layouts[0].squares[i].shopModel;
    });
}

void Document::undo() {
    if (undo_.empty() || moving()) return;
    redo_.push_back(std::move(state_));
    state_ = std::move(undo_.back());
    undo_.pop_back();
    endStep();
    setLayout(layout_);
    changed();
}

void Document::redo() {
    if (redo_.empty() || moving()) return;
    undo_.push_back(std::move(state_));
    state_ = std::move(redo_.back());
    redo_.pop_back();
    endStep();
    setLayout(layout_);
    changed();
}

std::string Document::open(const std::string& path) {
    boardfile::PackageResult r = boardfile::loadPackage(path);
    if (!r.settings || r.layouts.empty()) {
        for (const auto& i : r.issues) {
            if (i.severity == boardfile::Severity::Error)
                return i.field.empty() ? i.message : i.field + ": " + i.message;
        }
        return "The board could not be read.";
    }
    for (const Board& b : r.layouts) {
        if (b.squares.empty() || b.squares.size() != r.layouts.front().squares.size())
            return "The board's layouts do not have the same number of squares.";
    }
    Document fresh;
    fresh.limits_ = limits_;
    fresh.state_ = {std::move(*r.settings), std::move(r.layouts)};
    // The board file counts where the two differ, except for the target.
    const Board& b = fresh.state_.layouts.front();
    boardfile::BoardSettings& s = fresh.state_.settings;
    s.initialCash = b.initialCash;
    s.baseSalary = b.baseSalary;
    s.salaryIncrement = b.salaryIncrement;
    s.maxDiceRoll = b.maxDiceRoll;
    fresh.saved_ = fresh.state_;
    fresh.path_ = path;
    *this = std::move(fresh);
    return {};
}

std::string Document::save(const std::string& path) {
    State out = state_;
    const std::string error = boardfile::savePackage(out.settings, out.layouts, path);
    if (!error.empty()) return error;
    state_ = std::move(out);
    saved_ = state_;
    path_ = path;
    endStep(); // a later change can be undone back to here
    changed();
    return {};
}

void Document::setLimits(const boardfile::Limits& limits) {
    limits_ = limits;
    changed();
}

void Document::check() const {
    if (checked_) return;
    issues_ = boardfile::checkBoard(state_.layouts, limits_, state_.settings.rules);
    for (boardfile::Issue& i : boardfile::checkSettings(state_.settings, state_.layouts)) issues_.push_back(std::move(i));
    unsaved_ = !(state_ == saved_);
    checked_ = true;
}

const std::vector<boardfile::Issue>& Document::issues() const {
    check();
    return issues_;
}

bool Document::unsaved() const {
    check();
    return unsaved_;
}

} // namespace boardeditor
