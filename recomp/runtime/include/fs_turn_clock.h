// The rules of the time limit in an online match: what is left, when extra time comes, and who is removed for not keeping
// to it. See fs_online_timer.h, which does it in the game. This part knows nothing of the game or of the room, so
// recomp/tests/unit/turn_clock.cpp can try it alone.
#pragma once

#include <cstdint>
#include <vector>

namespace OnlineTimer {

constexpr double kAnswer = 30;       // for what somebody is asked in another player's turn
constexpr double kPatience = 30;     // for a computer that is slow, or that doesn't keep to the limit
constexpr double kPlaysOn = 60, kPlaysOnInAll = 240;    // for the computer that finishes a turn: an arcade game takes it a while

// What the host chose with the room.
struct Rules {
    int seconds = 0;         // for a turn; 0 is no limit
    int extraSeconds = 0;    // 0 is no extra time
    int extraEvery = 4;      // turns until a player gets another one
};

// What travels with a decision of a seat, which was made here.
constexpr std::uint16_t kNoTime = 0xFFFF;
struct Stamp {
    bool up = false;                 // the computer decided, because the player's time was up
    std::uint16_t left = kNoTime;    // of the turn, in tenths of a second
    bool extra = false;              // with the extra time, which has been used in this turn
};

class TurnClock {
public:
    Rules rules;

    // What the clock has the match do. Of `seat`, here or elsewhere.
    struct Match {
        virtual ~Match() = default;
        virtual bool decideOnce(int seat) = 0;    // the computer answers this one question. False if it can't now
        virtual bool finishTurn(int seat) = 0;    // and this the rest of the turn
        virtual void useExtra(int seat) = 0;      // everybody learns of it, here too, with extends()
        virtual void sendAway(int seat) = 0;      // they don't keep to the limit
        virtual void getsExtra(int seat, int saved) = 0;
        virtual void isUp(int seat, bool here) = 0;
    };

    // `turn` counts the turns of all players from 0. Everybody goes back to the beginning of this turn with turnAgain;
    // `whole` is whether this copy has seen the match from its start.
    void matchStarts();
    void turnBegins(std::uint32_t turn, int seat);
    void turnAgain(std::uint32_t turn, std::uint8_t attempt, bool whole);

    // Call each frame, and frame() after it if the match isn't paused and somebody decides.
    void tick();
    // A screen looks for a press of the player.
    void looks() { sinceLook_ = 0; }
    enum class Plays { Here, Elsewhere, Computer };
    struct Frame {
        double passed;     // seconds since the last one
        int seat;          // who decides
        Plays plays;       // and who does it for them
        int mode;          // GameProgress's
        int current;       // whose turn that says it is
        bool begun;        // the first turn has
    };
    void frame(const Frame& now, Match& match);

    // `up` is whether the computer decides because time is up.
    Stamp stampFor(int seat, bool up) const;
    // A decision from elsewhere has been used. True if the computer answered in another player's turn.
    bool took(int seat, const Stamp& stamp, Match& match);
    // Extra time that a player's computer says it uses in a turn. False if that can't be.
    bool extends(int seat, std::uint32_t turn, std::uint8_t attempt);

    struct Shows {
        int seat;            // -1 is nobody
        double left;
        bool runs, up;
        int extra;           // how often the player can still use extra time; -1 is nothing to show
    };
    Shows shows(bool begun) const;

    // How often a player can still use extra time.
    int saved(int seat) const { return extraOf(seat).saved; }

private:
    struct Extra {
        int saved = 1;           // now
        bool usedNow = false;    // in the turn that is played
    };
    Extra extraOf(int seat) const;
    double whole() const { return rules.seconds + (turn_.extra ? rules.extraSeconds : 0); }
    void begin();

    struct {
        int seat = -1;
        double left = 0;
        double waited = 0, spent = 0;    // for a player elsewhere, as seen here: for this decision, and in the whole turn
        bool up = false;
        bool extra = false;              // has been added to what is left
    } turn_;
    struct {
        int seat = -1;
        double left = 0;
    } answer_;                           // while somebody is asked in another player's turn
    // Every copy counts the turns, so nobody can use extra time that they don't have.
    struct Use {
        int seat;
        std::uint32_t turn;
        std::uint8_t attempt;
    };
    std::vector<int> turns_;             // who played each turn of the match, up to the one now
    std::vector<Use> used_;
    bool whole_ = true;                  // Whoever begins to watch later doesn't know the turns before.
    int sinceLook_ = 1000;               // frames
    bool runs_ = false;
};

} // namespace OnlineTimer
