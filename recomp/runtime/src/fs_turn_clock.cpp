// See fs_turn_clock.h.
#include "fs_turn_clock.h"

#include <algorithm>

namespace OnlineTimer {
namespace {
constexpr int kMostSaved = 3;
constexpr int kModeOrder = 2, kModeVictory = 0x75, kModeVictoryLast = 0x76, kModeOver = 0xB5, kModeArcadeOpens = 0x7B, kModeArcade = 0x7C;
} // namespace

TurnClock::Extra TurnClock::extraOf(int seat) const {
    Extra extra;
    int played = 0;
    for (std::uint32_t turn = 0; turn < turns_.size(); ++turn) {
        if (turns_[turn] != seat) continue;
        if (played != 0 && played % rules.extraEvery == 0) extra.saved = std::min(extra.saved + 1, kMostSaved);
        ++played;
        extra.usedNow = std::ranges::any_of(used_, [&](const Use& use) { return use.seat == seat && use.turn == turn; }) && (extra.saved > 0 || !whole_);
        if (extra.usedNow) extra.saved = std::max(extra.saved - 1, 0);
    }
    if (turns_.empty() || turns_.back() != seat) extra.usedNow = false;
    return extra;
}

void TurnClock::begin() {
    turn_ = {};
    answer_ = {};
}

void TurnClock::turnBegins(std::uint32_t turn, int seat) {
    begin();
    turns_.resize(turn, -1);
    turns_.push_back(seat);
}

void TurnClock::turnAgain(std::uint32_t turn, std::uint8_t attempt, bool whole) {
    begin();
    sinceLook_ = 1000;
    runs_ = false;
    whole_ = whole_ && whole;
    turns_.resize(turn, -1);
    std::erase_if(used_, [&](const Use& use) { return use.turn >= turn && use.attempt != attempt; });
}

void TurnClock::matchStarts() {
    turns_.clear();
    used_.clear();
    whole_ = true;
    turnAgain(0, 0, true);
}

bool TurnClock::extends(int seat, std::uint32_t turn, std::uint8_t attempt) {
    constexpr std::size_t kMost = 400;
    if (used_.size() >= kMost || rules.extraSeconds == 0) return false;
    if (std::ranges::any_of(used_, [&](const Use& use) { return use.seat == seat && use.turn == turn && use.attempt == attempt; })) return false;
    used_.push_back({seat, turn, attempt});
    return true;
}

void TurnClock::tick() {
    sinceLook_ = std::min(sinceLook_ + 1, 1000);
    runs_ = false;
}

void TurnClock::frame(const Frame& now, Match& match) {
    if (rules.seconds == 0) return;
    // A frame that takes longer is the computer's doing, not the player's.
    const double passed = std::min(now.passed, 0.25);
    const double answer = std::min(kAnswer, static_cast<double>(rules.seconds));
    const int seat = now.seat, mode = now.mode;
    const bool playing = now.begun && mode != kModeOrder && (mode < kModeVictory || mode > kModeVictoryLast) && mode != kModeOver;
    // In the slime race all players choose, and each of them is the current one then.
    const bool arcade = mode == kModeArcadeOpens || mode == kModeArcade;
    const bool own = playing && seat == (arcade ? turn_.seat : now.current);
    if (own) {
        answer_ = {};
        if (turn_.seat != seat) turn_ = {seat, static_cast<double>(rules.seconds)};
        if (!turn_.extra && rules.extraSeconds != 0)
            if (const Extra extra = extraOf(seat); extra.usedNow) {
                turn_.extra = true;
                turn_.left += rules.extraSeconds;
                match.getsExtra(seat, extra.saved);
            }
    } else if (answer_.seat != seat) {
        answer_ = {seat, answer};
    }
    const bool here = now.plays == Plays::Here;
    if (sinceLook_ > 2 || now.plays == Plays::Computer) return;
    runs_ = !(own && turn_.up);
    double& left = own ? turn_.left : answer_.left;
    left -= passed;
    if (!own) {
        if (left > 0) return;
        if (!here) {
            if (left < -kPatience) match.sendAway(seat);
        } else if (match.decideOnce(seat)) {
            left = answer;    // for the next question, once this one is answered
        }
        return;
    }
    if (here) {
        if (left > 0) return;
        if (!turn_.extra && !turns_.empty() && turns_.back() == seat && rules.extraSeconds != 0 && extraOf(seat).saved > 0)
            return match.useExtra(seat);    // The next frame adds it.
        if (!match.finishTurn(seat)) return;
        turn_.up = true;
        return match.isUp(seat, true);
    }
    // Only their computer says when it is up. But it can't take much longer for a decision than it says is left, nor
    // go on saying that there is time.
    turn_.waited += passed;
    turn_.spent += passed;
    if (turn_.up ? turn_.waited > kPlaysOn || turn_.spent > kPlaysOnInAll : left < -kPatience || turn_.spent > 2 * whole() + kPatience) match.sendAway(seat);
}

Stamp TurnClock::stampFor(int seat, bool up) const {
    Stamp stamp;
    stamp.up = up;
    if (seat == turn_.seat && rules.seconds != 0) stamp.left = static_cast<std::uint16_t>(std::clamp(turn_.left * 10, 0.0, 65534.0)), stamp.extra = turn_.extra;
    return stamp;
}

bool TurnClock::took(int seat, const Stamp& stamp, Match& match) {
    if (rules.seconds == 0) return false;
    if (turn_.seat == seat && stamp.left != kNoTime) {
        // The extra time can be known here before the decisions that were made without it have been used.
        const double extra = (static_cast<int>(turn_.extra) - static_cast<int>(stamp.extra)) * rules.extraSeconds;
        turn_.left = std::min({stamp.left / 10.0 + extra, turn_.left + turn_.waited, whole()});    // never more than before
        turn_.waited = 0;
        if (stamp.up && !turn_.up) {
            turn_.up = true;
            turn_.spent = 0;
            match.isUp(seat, false);
        }
    } else if (stamp.up && answer_.seat == seat) {
        answer_.left = std::min(kAnswer, static_cast<double>(rules.seconds));
        return true;
    }
    return false;
}

TurnClock::Shows TurnClock::shows(bool begun) const {
    if (rules.seconds == 0) return {-1, 0, false, false, -1};
    const bool answers = answer_.seat >= 0 && begun;
    Shows all{answers ? answer_.seat : turn_.seat, std::max(0.0, answers ? answer_.left : turn_.left), runs_, !answers && turn_.up, -1};
    if (all.seat >= 0 && !answers && !all.up && whole_ && rules.extraSeconds != 0) all.extra = extraOf(all.seat).saved;
    return all;
}

} // namespace OnlineTimer
