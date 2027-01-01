#include "boardfile/edit.h"

#include <algorithm>
#include <utility>

namespace boardfile {
namespace {

constexpr int kRemoved = -1;

// Moves square i to newNumber[i], or removes it.
void renumber(Board& board, const std::vector<int>& newNumber) {
    const auto find = [&](std::uint8_t square, int missing) {
        if (square >= newNumber.size()) return square; // already pointed nowhere
        return static_cast<std::uint8_t>(newNumber[square] == kRemoved ? missing
                                                                       : newNumber[square]);
    };
    std::vector<std::pair<int, Square>> kept;
    for (std::size_t i = 0; i < board.squares.size(); ++i) {
        const int number = i < newNumber.size() ? newNumber[i] : kRemoved;
        if (number == kRemoved) continue;
        Square s = board.squares[i];
        for (Waypoint& w : s.waypoints) {
            w.entry = find(w.entry, kNoSquare);
            for (std::uint8_t& d : w.destinations) d = find(d, kNoSquare);
            // Used destinations come first.
            std::stable_partition(w.destinations.begin(), w.destinations.end(),
                                  [](std::uint8_t d) { return d != kNoSquare; });
            if (w.entry == kNoSquare) w = {};
        }
        std::stable_partition(s.waypoints.begin(), s.waypoints.end(),
                              [](const Waypoint& w) { return w.entry != kNoSquare; });
        if (paramIsSquare(s.type)) s.param = find(s.param, kNoSquare);
        kept.emplace_back(number, s);
    }
    std::sort(kept.begin(), kept.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    board.squares.clear();
    for (auto& [number, square] : kept) board.squares.push_back(square);
}

} // namespace

bool paramIsSquare(SquareType t) {
    return (t >= SquareType::BackStreetA && t <= SquareType::BackStreetE) ||
           (t >= SquareType::OneWayAlleyDoorA && t <= SquareType::LiftEnd);
}

int repairWarps(Board& board) {
    int repaired = 0;
    for (std::size_t i = 0; i < board.squares.size(); ++i) {
        Square& s = board.squares[i];
        const bool warp = (s.type >= SquareType::BackStreetA && s.type <= SquareType::BackStreetE) ||
                          (s.type >= SquareType::OneWayAlleyDoorA && s.type <= SquareType::OneWayAlleyDoorD);
        if (!warp || s.param < board.squares.size()) continue;
        s.param = 0;
        for (const Waypoint& w : s.waypoints) {
            const auto next = std::find_if(w.destinations.begin(), w.destinations.end(),
                                           [&](std::uint8_t d) { return d < board.squares.size() && d != i; });
            if (w.entry == kNoSquare || next == w.destinations.end()) continue;
            s.param = *next;
            break;
        }
        ++repaired;
    }
    return repaired;
}

void removeSquares(std::vector<Board>& layouts, const std::vector<int>& squares) {
    for (Board& board : layouts) {
        std::vector<int> number;
        int next = 0;
        for (std::size_t i = 0; i < board.squares.size(); ++i) {
            const bool remove =
                std::find(squares.begin(), squares.end(), static_cast<int>(i)) != squares.end();
            number.push_back(remove ? kRemoved : next++);
        }
        renumber(board, number);
    }
}

void renumberSquare(std::vector<Board>& layouts, int from, int to) {
    for (Board& board : layouts) {
        const int count = static_cast<int>(board.squares.size());
        if (from < 0 || to < 0 || from >= count || to >= count) continue;
        std::vector<int> number(count);
        for (int i = 0; i < count; ++i) {
            number[i] = i == from              ? to
                        : i > from && i <= to  ? i - 1
                        : i < from && i >= to  ? i + 1
                                               : i;
        }
        renumber(board, number);
    }
}

} // namespace boardfile
