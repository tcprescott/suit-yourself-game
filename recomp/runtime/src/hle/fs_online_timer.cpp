// See fs_online_timer.h. The computer takes over through FsSeats, on the computer of the player whose time is up; the
// others get its decisions like any other. A pause stops the clock, and so does a connection that is lost.
#include "fs_online_timer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

#include "fs_game_menu.h"
#include "fs_match_log.h"
#include "fs_online_auction.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_seats.h"
#include "memory.h"
#include "runtime_log.h"

namespace OnlineTimer {
namespace {
using Time = std::chrono::steady_clock;

constexpr uint32_t kProgress = 0x80817708, kMode = 0x38, kCurrent = 0x408;
constexpr int kModeOrder = 2, kModeVictory = 0x75, kModeVictoryLast = 0x76, kModeOver = 0xB5, kModeArcadeOpens = 0x7B, kModeArcade = 0x7C;
constexpr double kAnswer = 30;       // for what somebody is asked in another player's turn
constexpr double kPatience = 30;     // for a computer that is slow, or that doesn't keep to the limit
constexpr double kPlaysOn = 60, kPlaysOnInAll = 240;    // for the computer that finishes a turn: an arcade game takes it a while

struct {
    int seat = -1;
    double left = 0;
    double waited = 0, spent = 0;    // for a player elsewhere, as seen here: for this decision, and in the whole turn
    bool up = false;
    bool extra = false;              // has been added to what is left
} g_turn;
struct {
    int seat = -1;
    double left = 0;
} g_answer;                          // while somebody is asked in another player's turn
// Every copy counts the turns, so nobody can use extra time that they don't have.
struct Use {
    int seat;
    uint32_t turn;
    uint8_t attempt;
};
std::vector<int> g_turns;            // who played each turn of the match, up to the one now
std::vector<Use> g_used;
bool g_whole = true;                 // Whoever begins to watch later doesn't know the turns before.
Time::time_point g_last;
int g_sinceLook = 1000;              // frames
bool g_runs = false;

std::string NameOf(int seat) {
    const int player = OnlineMatch::PlayerOf(seat);
    return player < 0 ? std::string() : OnlineRoom::Players()[static_cast<std::size_t>(player)];
}

void SendAway(int player) {
    if (!OnlineRoom::IsHost() || player == netplay::kHostId) return;
    RT_LOG(RT_TAG_RUNTIME) << "Online: player " << player << " doesn't keep to the time limit" << std::endl;
    OnlineRoom::Remove(static_cast<uint8_t>(player));
}

struct Extra {
    int saved = 1;           // now
    bool usedNow = false;    // in the turn that is played
};
Extra ExtraOf(int seat) {
    Extra extra;
    int played = 0;
    for (uint32_t turn = 0; turn < g_turns.size(); ++turn) {
        if (g_turns[turn] != seat) continue;
        if (played != 0 && played % OnlineRoom::ExtraEvery() == 0) extra.saved = std::min(extra.saved + 1, kMostSaved);
        ++played;
        extra.usedNow = std::ranges::any_of(g_used, [&](const Use& use) { return use.seat == seat && use.turn == turn; }) && (extra.saved > 0 || !g_whole);
        if (extra.usedNow) extra.saved = std::max(extra.saved - 1, 0);
    }
    if (g_turns.empty() || g_turns.back() != seat) extra.usedNow = false;
    return extra;
}

void AddExtra(int seat, int saved) {
    using FsGameMenu::Words;
    g_turn.extra = true;
    g_turn.left += OnlineRoom::ExtraSeconds();
    RT_LOG(RT_TAG_RUNTIME) << "Online: seat " << seat << " uses extra time, " << saved << " left" << std::endl;
    MatchLog::Event("extra_time", {{"player", seat}});
    OnlineRoom::Tell(NameOf(seat) + Words(" gets extra time: ", " reçoit du temps en plus : ", " recibe tiempo extra: ") + LimitText(OnlineRoom::ExtraSeconds()) + ".", "Time");
}

double Whole() { return OnlineRoom::MoveSeconds() + (g_turn.extra ? OnlineRoom::ExtraSeconds() : 0); }

void Begin() {
    g_turn = {};
    g_answer = {};
}

} // namespace

void TurnBegins(uint32_t turn, int seat) {
    Begin();
    g_turns.resize(turn, -1);
    g_turns.push_back(seat);
}
void TurnAgain(uint32_t turn, uint8_t attempt, bool whole) {
    Begin();
    g_sinceLook = 1000;
    g_runs = false;
    g_whole = g_whole && whole;
    g_turns.resize(turn, -1);
    std::erase_if(g_used, [&](const Use& use) { return use.turn >= turn && use.attempt != attempt; });
}
void MatchStarting() {
    g_turns.clear();
    g_used.clear();
    g_whole = true;
    TurnAgain(0, 0, true);
}

bool Extends(int seat, uint32_t turn, uint8_t attempt) {
    constexpr std::size_t kMost = 400;
    if (g_used.size() >= kMost || OnlineRoom::ExtraSeconds() == 0) return false;
    if (std::ranges::any_of(g_used, [&](const Use& use) { return use.seat == seat && use.turn == turn && use.attempt == attempt; })) return false;
    g_used.push_back({seat, turn, attempt});
    return true;
}

void Looks(uint32_t input) {
    // Which procVirtualKey the screen has. The players' boxes are always there and take no press, and an auction ends by itself.
    constexpr uint32_t kBoxes = 0x8011F394, kNothing = 0x80097298, kBid = 0x8012EDE8;
    if (Memory::Read32(input + 4) == 0) return;
    const uint32_t screen = Memory::Read32(Memory::Read32(input) + 0x10);
    if (screen != kBoxes && screen != kNothing && screen != kBid) g_sinceLook = 0;
}

void EveryFrame() {
    const Time::time_point time = Time::now();
    // A frame that takes longer is the computer's doing, not the player's.
    const double passed = std::min(std::chrono::duration<double>(time - g_last).count(), 0.25);
    g_last = time;
    g_sinceLook = std::min(g_sinceLook + 1, 1000);
    g_runs = false;
    const int limit = OnlineRoom::MoveSeconds();
    const uint32_t progress = Memory::Read32(kProgress);
    if (limit == 0 || progress == 0 || OnlineRoom::Paused() || OnlineRoom::Waits()) return;
    const int seat = FsSeats::Deciding(), player = OnlineMatch::PlayerOf(seat);
    if (player < 0) return;
    const int mode = static_cast<int>(Memory::Read32(progress + kMode));
    const bool match = OnlineMatch::Begun() && mode != kModeOrder && (mode < kModeVictory || mode > kModeVictoryLast) && mode != kModeOver;
    // In the slime race all players choose, and each of them is the current one then.
    const bool arcade = mode == kModeArcadeOpens || mode == kModeArcade;
    const bool own = match && seat == (arcade ? g_turn.seat : static_cast<int>(Memory::Read32(progress + kCurrent)));
    if (own) {
        g_answer = {};
        if (g_turn.seat != seat) g_turn = {seat, static_cast<double>(limit)};
        if (!g_turn.extra && OnlineRoom::ExtraSeconds() != 0)
            if (const Extra extra = ExtraOf(seat); extra.usedNow) AddExtra(seat, extra.saved);
    } else if (g_answer.seat != seat) {
        g_answer = {seat, std::min(kAnswer, static_cast<double>(limit))};
    }
    const FsSeats::Plays plays = FsSeats::Who(seat);
    const bool here = plays == FsSeats::Plays::Person;
    if (g_sinceLook > 2 || !(here || plays == FsSeats::Plays::Elsewhere)) return;
    g_runs = !(own && g_turn.up);
    double& left = own ? g_turn.left : g_answer.left;
    left -= passed;
    if (!own) {
        if (left > 0) return;
        if (!here) {
            if (left < -kPatience) SendAway(player);
        } else if (FsSeats::DecideOnce(seat)) {
            left = std::min(kAnswer, static_cast<double>(limit));    // for the next question, once this one is answered
        }
        return;
    }
    if (here) {
        if (left > 0) return;
        if (!g_turn.extra && !g_turns.empty() && g_turns.back() == seat && OnlineRoom::ExtraSeconds() != 0 && ExtraOf(seat).saved > 0) {
            OnlineMatch::UseExtraTime(seat);
            return;    // The next frame adds it.
        }
        if (!FsSeats::FinishTurn(seat)) return;
        g_turn.up = true;
        RT_LOG(RT_TAG_RUNTIME) << "Online: the time of seat " << seat << " is up" << std::endl;
        MatchLog::Event("time_up", {{"player", seat}});
        return;
    }
    // Only their computer says when it is up. But it can't take much longer for a decision than it says is left, nor
    // go on saying that there is time.
    g_turn.waited += passed;
    g_turn.spent += passed;
    if (g_turn.up ? g_turn.waited > kPlaysOn || g_turn.spent > kPlaysOnInAll : left < -kPatience || g_turn.spent > 2 * Whole() + kPatience) SendAway(player);
}

Stamp For(int seat) {
    Stamp stamp;
    stamp.up = FsSeats::TimeIsUp(seat);
    if (seat == g_turn.seat && OnlineRoom::MoveSeconds() != 0) stamp.left = static_cast<uint16_t>(std::clamp(g_turn.left * 10, 0.0, 65534.0)), stamp.extra = g_turn.extra;
    return stamp;
}

void Took(int seat, const Stamp& stamp, bool asks) {
    if (OnlineRoom::MoveSeconds() == 0) return;
    if (g_turn.seat == seat && stamp.left != kNoTime) {
        // The extra time can be known here before the decisions that were made without it have been used.
        const double extra = (static_cast<int>(g_turn.extra) - static_cast<int>(stamp.extra)) * OnlineRoom::ExtraSeconds();
        g_turn.left = std::min({stamp.left / 10.0 + extra, g_turn.left + g_turn.waited, Whole()});    // never more than before
        g_turn.waited = 0;
        if (stamp.up && !g_turn.up) {
            g_turn.up = true;
            g_turn.spent = 0;
            RT_LOG(RT_TAG_RUNTIME) << "Online: the time of seat " << seat << " is up there" << std::endl;
            MatchLog::Event("time_up", {{"player", seat}});
        }
    } else if (stamp.up && g_answer.seat == seat) {
        g_answer.left = std::min(kAnswer, static_cast<double>(OnlineRoom::MoveSeconds()));
        if (asks && OnlineMatch::Begun())
            OnlineRoom::Tell(NameOf(seat) + FsGameMenu::Words(" took too long, so the computer answered.", " a trop attendu : l'ordinateur a répondu.",
                                                              " tardó demasiado y respondió el ordenador."), "Time");
    }
}

std::optional<Clock> Now() {
    if (!OnlineMatch::Playing() || OnlineRoom::MoveSeconds() == 0) return std::nullopt;
    const bool answers = g_answer.seat >= 0 && OnlineMatch::Begun();
    const int seat = answers ? g_answer.seat : g_turn.seat;
    Clock clock{seat, NameOf(seat), std::max(0.0, answers ? g_answer.left : g_turn.left), g_runs, !answers && g_turn.up};
    if (seat < 0 || clock.name.empty()) return std::nullopt;
    if (!answers && !clock.up && g_whole && OnlineRoom::ExtraSeconds() != 0) clock.extra = ExtraOf(seat).saved;
    return clock;
}

std::string Text(const Clock& clock) {
    using FsGameMenu::Words;
    if (clock.up)
        return clock.name + Words(": time is up. The computer finishes this turn.", " : temps écoulé. L'ordinateur finit ce tour.", ": se acabó el tiempo. El ordenador termina el turno.");
    std::string text = clock.name + ": " + Digits(static_cast<int>(std::ceil(clock.left)));
    if (clock.extra >= 0) text += Words("  (extra time: ", "  (temps en plus : ", "  (tiempo extra: ") + std::to_string(clock.extra) + ")";
    return text;
}

} // namespace OnlineTimer
