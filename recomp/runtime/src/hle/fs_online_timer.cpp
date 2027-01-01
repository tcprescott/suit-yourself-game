// See fs_online_timer.h; the rules are in fs_turn_clock.cpp. The computer takes over through FsSeats, on the computer of
// the player whose time is up; the others get its decisions like any other. A pause stops the clock, and so does a connection that is lost.
#include "fs_online_timer.h"

#include <chrono>
#include <cmath>
#include <utility>

#include "fs_game_menu.h"
#include "fs_match_log.h"
#include "fs_online_auction.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_seats.h"
#include "fs_turn_clock.h"
#include "memory.h"
#include "runtime_log.h"

namespace OnlineTimer {
namespace {
using Time = std::chrono::steady_clock;

constexpr uint32_t kProgress = 0x80817708, kMode = 0x38, kCurrent = 0x408;

TurnClock g_clock;
Time::time_point g_last;

// With what the room has now.
TurnClock& Clocks() {
    g_clock.rules = {OnlineRoom::MoveSeconds(), OnlineRoom::ExtraSeconds(), OnlineRoom::ExtraEvery()};
    return g_clock;
}

std::string NameOf(int seat) {
    const int player = OnlineMatch::PlayerOf(seat);
    return player < 0 ? std::string() : OnlineRoom::Players()[static_cast<std::size_t>(player)];
}

void SendAway(int player) {
    if (!OnlineRoom::IsHost() || player == netplay::kHostId) return;
    RT_LOG(RT_TAG_RUNTIME) << "Online: player " << player << " doesn't keep to the time limit" << std::endl;
    OnlineRoom::Remove(static_cast<uint8_t>(player));
}

struct : TurnClock::Match {
    bool decideOnce(int seat) override { return FsSeats::DecideOnce(seat); }
    bool finishTurn(int seat) override { return FsSeats::FinishTurn(seat); }
    void useExtra(int seat) override { OnlineMatch::UseExtraTime(seat); }
    void sendAway(int seat) override { SendAway(OnlineMatch::PlayerOf(seat)); }
    void getsExtra(int seat, int saved) override {
        using FsGameMenu::Words;
        RT_LOG(RT_TAG_RUNTIME) << "Online: seat " << seat << " uses extra time, " << saved << " left" << std::endl;
        MatchLog::Event("extra_time", {{"player", seat}});
        OnlineRoom::Tell(NameOf(seat) + Words(" gets extra time: ", " reçoit du temps en plus : ", " recibe tiempo extra: ") + LimitText(OnlineRoom::ExtraSeconds()) + ".", "Time");
    }
    void isUp(int seat, bool here) override {
        RT_LOG(RT_TAG_RUNTIME) << "Online: the time of seat " << seat << (here ? " is up" : " is up there") << std::endl;
        MatchLog::Event("time_up", {{"player", seat}});
    }
} g_match;

} // namespace

void TurnBegins(uint32_t turn, int seat) { Clocks().turnBegins(turn, seat); }
void TurnAgain(uint32_t turn, uint8_t attempt, bool whole) { Clocks().turnAgain(turn, attempt, whole); }
void MatchStarting() { Clocks().matchStarts(); }
bool Extends(int seat, uint32_t turn, uint8_t attempt) { return Clocks().extends(seat, turn, attempt); }

void Looks(uint32_t input) {
    // Which procVirtualKey the screen has. The players' boxes are always there and take no press, and an auction ends by itself.
    constexpr uint32_t kBoxes = 0x8011F394, kNothing = 0x80097298, kBid = 0x8012EDE8;
    if (Memory::Read32(input + 4) == 0) return;
    const uint32_t screen = Memory::Read32(Memory::Read32(input) + 0x10);
    if (screen != kBoxes && screen != kNothing && screen != kBid) g_clock.looks();
}

void EveryFrame() {
    const Time::time_point time = Time::now();
    const double passed = std::chrono::duration<double>(time - g_last).count();
    g_last = time;
    TurnClock& clock = Clocks();
    clock.tick();
    const uint32_t progress = Memory::Read32(kProgress);
    if (clock.rules.seconds == 0 || progress == 0 || OnlineRoom::Paused() || OnlineRoom::Waits()) return;
    const int seat = FsSeats::Deciding();
    if (OnlineMatch::PlayerOf(seat) < 0) return;
    const FsSeats::Plays plays = FsSeats::Who(seat);
    clock.frame({passed, seat,
                 plays == FsSeats::Plays::Person ? TurnClock::Plays::Here : plays == FsSeats::Plays::Elsewhere ? TurnClock::Plays::Elsewhere : TurnClock::Plays::Computer,
                 static_cast<int>(Memory::Read32(progress + kMode)), static_cast<int>(Memory::Read32(progress + kCurrent)), OnlineMatch::Begun()}, g_match);
}

Stamp For(int seat) { return Clocks().stampFor(seat, FsSeats::TimeIsUp(seat)); }

void Took(int seat, const Stamp& stamp, bool asks) {
    if (Clocks().took(seat, stamp, g_match) && asks && OnlineMatch::Begun())
        OnlineRoom::Tell(NameOf(seat) + FsGameMenu::Words(" took too long, so the computer answered.", " a trop attendu : l'ordinateur a répondu.",
                                                          " tardó demasiado y respondió el ordenador."), "Time");
}

std::optional<Clock> Now() {
    if (!OnlineMatch::Playing()) return std::nullopt;
    const TurnClock::Shows shows = Clocks().shows(OnlineMatch::Begun());
    if (shows.seat < 0) return std::nullopt;
    Clock clock{shows.seat, NameOf(shows.seat), shows.left, shows.runs, shows.up, shows.extra};
    return clock.name.empty() ? std::nullopt : std::optional(std::move(clock));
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
