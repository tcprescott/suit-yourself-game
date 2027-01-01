// Ported from Fortune Avenue's autopath.cpp (GPL-3.0),
// https://github.com/FortuneStreetModding/fortune-avenue-qt at b866276.
// Changes: works on boardfile::Board instead of Qt objects, replaces the search
// for cycles by a check for shared neighbors, and never creates more than the 4
// destinations per square that the game has room for.
#include "boardfile/autopath.h"

#include <algorithm>
#include <cstdlib>
#include <tuple>

namespace boardfile {
namespace {

constexpr int kMaxGap = 80; // neighbors are 64 apart
constexpr std::size_t kMaxLinks = 4;

bool contains(const std::vector<int>& list, int v) {
    return std::find(list.begin(), list.end(), v) != list.end();
}

std::vector<int> targets(const Board& board, const std::vector<int>& only) {
    std::vector<int> out;
    const int count = static_cast<int>(board.squares.size());
    for (int i = 0; i < count; ++i) {
        if (only.empty() || contains(only, i)) out.push_back(i);
    }
    return out;
}

bool isTransport(SquareType t) {
    return t >= SquareType::OneWayAlleyDoorA && t <= SquareType::LiftEnd;
}

// Whether players may walk from one type to the other.
bool canWalk(SquareType from, SquareType to) {
    switch (from) {
    case SquareType::OneWayAlleyDoorA:
    case SquareType::OneWayAlleyDoorB:
    case SquareType::OneWayAlleyDoorC:
    case SquareType::OneWayAlleyDoorD:
        return to != SquareType::LiftStart && to != SquareType::Magmalice &&
               to != SquareType::LiftEnd;
    case SquareType::LiftStart:
        return to == SquareType::Magmalice || to == SquareType::LiftEnd || !isTransport(to);
    case SquareType::Magmalice:
        return to == SquareType::LiftStart || !isTransport(to);
    case SquareType::OneWayAlleyEnd:
    case SquareType::LiftEnd:
        return !isTransport(to);
    default:
        return to != SquareType::OneWayAlleyEnd && to != SquareType::LiftEnd;
    }
}

bool leadsTo(const Square& from, int to) {
    for (const Waypoint& w : from.waypoints) {
        for (std::uint8_t d : w.destinations) {
            if (d == to) return true;
        }
    }
    return false;
}

void sortWaypoints(Square& s) {
    for (Waypoint& w : s.waypoints) std::sort(w.destinations.begin(), w.destinations.end());
    std::sort(s.waypoints.begin(), s.waypoints.end(), [](const Waypoint& a, const Waypoint& b) {
        return std::tie(a.entry, a.destinations) < std::tie(b.entry, b.destinations);
    });
}

// Directions in the order of the bits in Square::autopathTurns.
constexpr int kDirections = 8;
constexpr int kStepX[kDirections] = {0, 0, -1, 1, -1, 1, -1, 1};
constexpr int kStepY[kDirections] = {-1, 1, 0, 0, -1, -1, 1, 1};

bool liesToward(int gap, int step, int tolerance) {
    if (step == 0) return std::abs(gap) <= tolerance;
    return step < 0 ? gap < 0 : gap > 0;
}

// The square in each direction, or -1.
std::array<int, kDirections> neighbors(const Board& board, int square) {
    const Square& s = board.squares[square];
    const int range = board.editor.autopathRange;
    const int tolerance = board.editor.straightLineTolerance;
    std::array<int, kDirections> out;
    out.fill(-1);
    for (int d = 0; d < kDirections; ++d) {
        for (std::size_t i = 0; i < board.squares.size() && out[d] < 0; ++i) {
            const int dx = board.squares[i].x - s.x;
            const int dy = board.squares[i].y - s.y;
            if (static_cast<int>(i) != square && std::abs(dx) <= range && std::abs(dy) <= range &&
                liesToward(dx, kStepX[d], tolerance) && liesToward(dy, kStepY[d], tolerance)) {
                out[d] = static_cast<int>(i);
            }
        }
    }
    // A diagonal only counts if nothing lies along either of its sides.
    const auto found = out;
    for (int d = 4; d < kDirections; ++d) {
        const int vertical = kStepY[d] < 0 ? 0 : 1;
        const int horizontal = kStepX[d] < 0 ? 2 : 3;
        if (found[vertical] >= 0 || found[horizontal] >= 0) out[d] = -1;
    }
    return out;
}

std::uint64_t turnBit(int from, int to) { return std::uint64_t{1} << (from * 8 + to); }

} // namespace

void autopath(Board& board, const std::vector<int>& only) {
    struct Edge {
        int distance; // squared
        int a, b;
    };
    const int count = std::min<int>(static_cast<int>(board.squares.size()), kNoSquare);
    std::vector<Edge> edges;
    for (int a = 0; a < count; ++a) {
        const Square& s = board.squares[a];
        for (int b = a + 1; b < count; ++b) {
            const Square& o = board.squares[b];
            const int dx = s.x - o.x;
            const int dy = s.y - o.y;
            const bool ride = isTransport(s.type) && isTransport(o.type) &&
                              (leadsTo(s, b) || leadsTo(o, a));
            // Only a ride can be long. Its length just has to sort last.
            if (std::abs(dx) <= kMaxGap && std::abs(dy) <= kMaxGap) {
                edges.push_back({dx * dx + dy * dy, a, b});
            } else if (ride) {
                edges.push_back({1 << 30, a, b});
            }
        }
    }
    std::stable_sort(edges.begin(), edges.end(),
                     [](const Edge& x, const Edge& y) { return x.distance < y.distance; });

    std::vector<std::vector<int>> linked(count), from(count), to(count);
    for (const Edge& e : edges) {
        const bool triangle = std::any_of(linked[e.a].begin(), linked[e.a].end(),
                                          [&](int n) { return contains(linked[e.b], n); });
        if (triangle) continue;
        linked[e.a].push_back(e.b);
        linked[e.b].push_back(e.a);
        const auto walk = [&](int a, int b) {
            if (!canWalk(board.squares[a].type, board.squares[b].type)) return;
            if (to[a].size() < kMaxLinks) to[a].push_back(b);
            if (from[b].size() < kMaxLinks) from[b].push_back(a);
        };
        walk(e.a, e.b);
        walk(e.b, e.a);
    }

    for (int i : targets(board, only)) {
        if (i >= count) break;
        Square& s = board.squares[i];
        s.waypoints.fill({});
        for (std::size_t w = 0; w < from[i].size(); ++w) {
            Waypoint& way = s.waypoints[w];
            way.entry = static_cast<std::uint8_t>(from[i][w]);
            std::size_t d = 0;
            for (int next : to[i]) {
                if (next != from[i][w] && d < way.destinations.size())
                    way.destinations[d++] = static_cast<std::uint8_t>(next);
            }
        }
        sortWaypoints(s);
    }
}

std::vector<int> autopathByTurns(Board& board, const std::vector<int>& only) {
    std::vector<int> skipped;
    for (int i : targets(board, only)) {
        const auto near = neighbors(board, i);
        if (std::count_if(near.begin(), near.end(), [](int n) { return n >= 0; }) > 4) {
            skipped.push_back(i);
            continue;
        }
        Square& s = board.squares[i];
        s.waypoints.fill({});
        std::size_t w = 0;
        for (int from = 0; from < kDirections; ++from) {
            if (near[from] < 0) continue;
            Waypoint way;
            std::size_t d = 0;
            for (int to = 0; to < kDirections; ++to) {
                if (to == from || near[to] < 0 || !(s.autopathTurns & turnBit(from, to))) continue;
                way.entry = static_cast<std::uint8_t>(near[from]);
                way.destinations[d++] = static_cast<std::uint8_t>(near[to]);
            }
            if (d > 0) s.waypoints[w++] = way;
        }
        sortWaypoints(s);
    }
    return skipped;
}

void learnTurns(Board& board, const std::vector<int>& only) {
    for (int i : targets(board, only)) {
        const auto near = neighbors(board, i);
        const auto direction = [&](std::uint8_t square) {
            if (square == kNoSquare) return -1;
            const auto it = std::find(near.begin(), near.end(), int{square});
            return it == near.end() ? -1 : static_cast<int>(it - near.begin());
        };
        Square& s = board.squares[i];
        s.autopathTurns = 0;
        for (const Waypoint& w : s.waypoints) {
            const int from = direction(w.entry);
            for (std::uint8_t d : w.destinations) {
                const int to = direction(d);
                if (from >= 0 && to >= 0) s.autopathTurns |= turnBit(from, to);
            }
        }
    }
}

} // namespace boardfile
