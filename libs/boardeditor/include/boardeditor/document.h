// The board being edited: its layouts, settings, undo history and file.
// Nothing here draws, so it can be tested on its own.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "boardfile/check.h"
#include "boardfile/settings.h"

namespace boardeditor {

struct State {
    boardfile::BoardSettings settings;
    std::vector<boardfile::Board> layouts; // never empty
};
bool operator==(const State& a, const State& b);

// What a shop costs to buy decides what its visitors pay. The formula is
// Fortune Avenue's default, which is close to what the game's boards use.
int usualPrice(int value);

// Two squares are linked if players can walk from one to the other.
bool isLinked(const boardfile::Board& board, int from, int to);
std::vector<int> exits(const boardfile::Board& board, int square);

class Document {
public:
    Document(); // a new board with only a bank

    const State& state() const { return state_; }
    const boardfile::Board& board() const { return state_.layouts[layout_]; }
    const boardfile::Square& square(int i) const { return board().squares[i]; }
    int count() const { return static_cast<int>(board().squares.size()); }

    int layout() const { return layout_; }
    void setLayout(int layout);
    void addLayout(); // a copy of the current one
    void removeLayout();

    // Any other change, as one step in the history. Steps in a row with the same
    // name are joined until endStep(), so typing a number is undone at once.
    void change(const std::string& name, const std::function<void(State&)>& edit);
    void endStep() { step_.clear(); }

    // Squares. New links are made to match, and custom paths are kept.
    int add(boardfile::SquareType type, int x, int y);
    void remove(const std::vector<int>& squares);
    std::vector<int> duplicate(const std::vector<int>& squares, int dx, int dy);
    void setType(const std::vector<int>& squares, boardfile::SquareType type);
    void setStart(int square);

    // Moving: beginMove, then moveBy as often as wanted, then endMove. The
    // distance counts from where the move began.
    void beginMove(const std::vector<int>& squares);
    void moveBy(int dx, int dy);
    void endMove();
    bool moving() const { return !moved_.empty(); }

    // Paths, in the current layout only.
    void toggleLink(int from, int to, bool oneWay);
    // Whether players who came from `entry` may go on to `exit`.
    bool turnAllowed(int square, int entry, int exit) const;
    void setTurn(int square, int entry, int exit, bool allowed);
    bool hasCustomPaths(int square) const;
    void resetPaths(const std::vector<int>& squares);

    void assignShops();

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    const std::string& path() const { return path_; }
    bool unsaved() const;
    // Both return an empty string on success, otherwise the error.
    std::string open(const std::string& path);
    std::string save(const std::string& path);

    // Problems, for the game the board will run in. Kept until the next change.
    const std::vector<boardfile::Issue>& issues() const;
    void setLimits(const boardfile::Limits& limits);

private:
    void commit(const std::string& name, State before);
    void changed();

    State state_;
    State saved_;
    std::vector<State> undo_, redo_;
    std::string step_;
    int layout_ = 0;
    std::string path_;
    State moveStart_;
    std::vector<int> moved_;
    boardfile::Limits limits_;
    mutable std::vector<boardfile::Issue> issues_;
    mutable bool unsaved_ = false;
    mutable bool checked_ = false; // whether issues_ and unsaved_ are up to date
    void check() const;
};

} // namespace boardeditor
