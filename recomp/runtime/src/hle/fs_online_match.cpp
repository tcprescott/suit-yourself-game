// The game was made for this. Each player's settings say whether they play on this computer. If not, the game takes
// their decisions from a log instead of from the controls, and it writes down every decision made here. Offline that
// second log goes nowhere; this file sends it to the others and fills the first one with theirs.
//
// The rules use the game's random numbers, and so do the pictures, which differ between computers. So the rules get
// random numbers of their own here, set again at each decision. What players could cheat with is drawn by all of them
// together (netplay::FairDraws).
#include "fs_online_match.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fs_audience.h"
#include "fs_chatter.h"
#include "fs_guest.h"
#include "fs_jump.h"
#include "fs_match_entry.h"
#include "fs_match_log.h"
#include "fs_match_setup.h"
#include "fs_match_state.h"
#include "fs_online.h"
#include "fs_online_arcade.h"
#include "fs_online_catchup.h"
#include "fs_online_moves.h"
#include "fs_online_room.h"
#include "fs_online_timer.h"
#include "fs_online_watch.h"
#include "fs_replay.h"
#include "fs_seats.h"
#include "fs_shared_log.h"
#include "fs_shared_replay.h"
#include "fs_speed.h"
#include "fs_test_play.h"
#include "fs_trades.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "netplay/fair.h"
#include "runtime_log.h"

namespace OnlineMatch {
namespace {

constexpr uint32_t kRandomState = 0x80814D68u;
constexpr uint32_t kVolatileFlags = 0x8081727Cu, kMatchSettings = 0x214u, kMatchSettingsSize = 0x250u;
// In the match settings, for each of the four players.
constexpr uint32_t kSeat = 4, kSeatSize = 0x84, kSeatUsed = 0, kSeatName = 4, kSeatCpu = 0x54, kSeatCpuHere = 0x58, kSeatRemote = 0x5C, kSeatPort = 0x60,
                   kSeatCharacter = 0x40, kSeatColor = 0x6C,
                   kSeatOwner = 0x76;    // the game keeps a console's number here when it plays online itself
constexpr std::size_t kPiece = 60'000;
constexpr uint32_t kSceneNumber = 0x2A8, kMainMenu = 12;
constexpr uint32_t kDecisionSize = 0x18u;    // Game::ST_PROGRESS_STREAM_DATA
constexpr uint8_t kConcedes = 1, kTimeIsUp = 2, kExtraTime = 4;    // flags of a decision
constexpr int kModeTurnBegins = 3;
constexpr std::size_t kMostWaiting = 2'000;    // from one player. Nobody can get past a draw alone, so there are never many.
constexpr uint32_t kLastRoll = 0x5734;    // in the board
constexpr uint32_t kCardBoard = FsGuest::kBoard + 0x51A4u, kPlaces = 64, kPlaceOwner = 0x80, kDeck = 0xC0;    // Gm_ChanceBoard
constexpr int kPatience = 120, kAuctionPatience = 3600;    // looks
constexpr uint32_t kManager = 0x8081774Cu, kArcadeGame = 0x458;    // Game::GameManager
constexpr uint32_t kCash = 0x408;            // Gm_Player
constexpr uint32_t kProgressMode = 0x38u, kProgressCurrent = 0x408u, kModeIsNew = 0x70u, kMenu = 0x314u, kRoll = 0x414u;

using RandomState = std::array<uint32_t, 4>;
using netplay::Bytes;
using netplay::kEveryone;
using netplay::kHostId;

// Between the games in a room. The first byte of each message.
enum class Kind : uint8_t {
    Start = 1,       // from the host, after Setup: see Match
    Decision = 2,    // the player's decision, u32 how many came before it in the match, u8 flags
                     // (kConcedes, kTimeIsUp, kExtraTime), u16 their time left (OnlineTimer::Stamp), u8 attempt
    Check = 3,       // u32 turn, u64 hash of the match (MatchState), u8 attempt
    Closed = 4,      // the last decision of a window that has closed, u32 how many came before it, u8 attempt
    Setup = 5,       // from the host, before Start: a piece of the match setup's text (libs/matchsetup)
    Repair = 6,      // for the host: this copy differs from the host's. Guests send everything to everybody, so that
                     // nobody can tell the players different things.
    Anchor = 8,      // 32 bytes: see FairDraws
    Part = 9,        // 32 bytes, for the next draw
    Rolling = 10,    // u32 how many decisions came before it, u8 attempt: the die is about to be thrown
    Auction = 11,    // from the host: a bid that counts, or the end; see fs_online_auction.cpp
    ExtraTime = 12,  // u32 how many decisions came before it, u8 seat, u32 turn, u8 attempt: see OnlineTimer
    Audience = 13,   // from the host: u32 how many decisions came before it, u32 the question's number, u16 votes for each
                     // choice, u8 attempt; see fs_audience.h
    State = 7,       // from the host: everybody goes back to the beginning of the turn; see TurnStart
};

struct Sent {
    uint8_t data[kDecisionSize];
    int mode() const { return data[0] << 8 | data[1]; }
    int player() const { return data[5]; }
    uint32_t number = 0;    // of decisions before it
    bool concedes = false;
    OnlineTimer::Stamp time;
    uint8_t attempt = 0;
    bool closes = false;    // the window is gone where this was pressed, so press until it is gone here too
    uint32_t mail = 0;      // the number of the message
};

Match g_match;
std::array<std::string, 4> g_names;    // for the seats of g_match; empty for the computer's
std::string g_sentSetup;                // on the host, for people who start to watch
std::string g_setup;    // that is arriving
int g_speed = 1;
matchsetup::Chat g_chat = matchsetup::Chat::Normal;

bool g_startWaiting = false, g_playing = false, g_alone = false, g_entering = false;
uint32_t g_decisions = 0, g_turn = 0;
int g_mode = -1;
int g_lastDecision = -1;                // its mode
uint32_t g_steps = 0, g_lastDecisionStep = 0;
RandomState g_untouched{};              // the random numbers when nothing has been drawn since then
Bytes g_ownSettings;                    // of this computer, to put back after another's match
std::array<std::deque<Sent>, netplay::kMaxPlayers> g_arrived;    // by who sent them
RandomState g_rules{}, g_pictures{};
bool g_inStep = false;
Sent g_pressed{};                       // the last press in a window here
std::vector<uint64_t> g_sums;           // of our own match, by turn
uint32_t g_check = 0;                   // the one of the turn that is played
bool g_wentBack = false;                // and the turn hasn't begun again yet
// When a copy differs from the host's, everybody plays the turn again from here, as the host had it. The attempt counts
// how often that happened, and what was sent in an earlier one is dropped. The random numbers are the same again, so
// nobody gets another roll out of it: see TurnStart in fs_online_catchup.h.
constexpr uint32_t kArcade = 0x238;       // one byte of the match settings
constexpr uint32_t kArcadeResultSize = 0x2E;
constexpr int kMostRepairs = 5;          // for one player in a match
TurnStart g_turnStart, g_goBack;
// For people who start to watch, on the host: the seats as g_turnStart has them, and what everybody has been sent since.
std::array<Match::Seat, 4> g_seatsThen;
std::array<std::string, 4> g_namesThen;
uint8_t g_concededThen = 0, g_attemptThen = 0;
std::vector<std::pair<uint8_t, Bytes>> g_since;
constexpr std::size_t kMostSince = 20'000;
// On the computer of somebody who watches: the match has been made and waits for its first turn, to go to g_goBack.
bool g_following = false;
bool g_begun = false;                    // it has had a first turn here
uint8_t g_concededBefore = 0;            // seats, for then
bool g_quitting = false;                 // stops watching, so nothing here counts any more
uint8_t g_attempt = 0, g_nextAttempt = 0;
bool g_goingBack = false;                // to g_goBack, as soon as it can be done
bool g_repairAsked = false;              // here, and no answer yet
int g_stalled = 0;                       // how often a decision was looked for that can't come any more
std::array<int, netplay::kMaxPlayers> g_repairs{};
// The draws that all players make together. A die is thrown once its player has said so, and from then on there is no
// way back. Who begins is another such draw, and so is all that a square can bring once somebody has stopped there.
constexpr int kModeDice = 5;
constexpr int kModeVictory = 118;    // the results wait for an OK
constexpr int kModeOrder = 2, kModeStop = 9;    // who begins; whether to stop on this square
constexpr uint8_t kActNone = 0x2D, kActStop = 1, kActThrow = 10;    // Game::EN_PSSD_ACT
netplay::FairDraws g_fair;
uint32_t g_draws = 0;                    // that have begun
std::optional<uint32_t> g_arcadeDraw;    // the one after the choice in this arcade game: see ArcadeDrawn
uint32_t g_arcadeGames = 0;              // that have opened in this turn
std::map<uint64_t, uint32_t> g_drawNumbers;    // of this turn, by what they are for: see DrawOf
std::optional<uint32_t> g_missing;       // a draw that waits for somebody's part
double g_waited = 0;                     // for it, in seconds
constexpr double kMostWaitForPart = 120;    // enough for a computer that takes long to load a match
Bytes g_secret;                          // what the random numbers are made from after the latest of these draws
bool g_stopped = false;                  // the next mode is what the square brings
bool g_drawing = false;                  // the match stands still until g_draw is known
uint64_t g_draw = 0;
bool g_throwing = false, g_reseedAfter = false;
std::array<uint8_t, 0x30> g_press{};     // the press that throws the die, for when it may
struct Throw {
    uint32_t number = 0;
    uint8_t attempt = 0;
    uint32_t mail = 0;
};
std::array<std::vector<Throw>, netplay::kMaxPlayers> g_throws;    // that the others have announced
std::array<std::vector<uint32_t>, netplay::kMaxPlayers> g_partMail;    // the numbers of the messages with the parts in g_fair
// What other guests sent for a match whose start has not arrived here yet, because the connection broke just then.
struct Early {
    uint8_t from;
    Bytes message;
    uint32_t number;
};
std::vector<Early> g_early;
constexpr std::size_t kMostEarly = 500;
bool g_repairLater = false;              // once there is a turn to go back to
constexpr std::size_t kMostThrows = 64;    // that haven't been thrown yet
uint32_t g_testedArcade = 0, g_testedCards = 0, g_testedAuction = 0;
// For a replay, without what is still hidden.
SharedLog::Recorder g_log{[](const std::string& json) { MatchLog::Data(json); }};
bool g_fromTheStart = false;
int g_wantedRoll = 0;                    // what the message says, to compare
std::map<uint32_t, FsAudience::Votes> g_audience;    // by the number of the question
std::optional<std::pair<uint32_t, uint8_t>> g_audienceSent;    // on the host: the question, and in which attempt
constexpr std::size_t kMostAudience = 16;

struct Sum {
    uint8_t attempt;
    uint8_t from;
    uint32_t turn;
    uint64_t sum;
};
std::vector<Sum> g_theirSums;           // of turns that haven't begun here
uint8_t g_self = kHostId;
std::array<bool, 4> g_concedes{};        // seats played here: with their next decision
std::array<bool, netplay::kMaxPlayers> g_left{};    // who is gone; what they sent before still counts
std::array<bool, netplay::kMaxPlayers> g_refused{};    // who sent a move that wasn't possible; nothing counts from there on
std::array<uint8_t, 4> g_taken{kNobody, kNobody, kNobody, kNobody};    // by seat: whose it was before the computer got it for that
constexpr int kVerdict = 900;            // frames that a guest waits for the host to remove a player whom it refused itself
int g_unconfirmed = 0;

RandomState ReadRandom() {
    RandomState state;
    for (uint32_t i = 0; i < 4; ++i) state[i] = Memory::Read32(kRandomState + i * 4);
    return state;
}
void WriteRandom(const RandomState& state) {
    for (uint32_t i = 0; i < 4; ++i) Memory::Write32(kRandomState + i * 4, state[i]);
}

uint32_t Mix(uint64_t& state) {    // splitmix64
    state += 0x9E3779B97F4A7C15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return static_cast<uint32_t>((z ^ (z >> 31)) >> 32);
}
void Follow(RandomState next) {
    next[0] |= 1;    // never all zero
    if (g_inStep) WriteRandom(next);
    else g_rules = next;
}
RandomState From(const netplay::Hash& hash) {
    RandomState next{};
    for (std::size_t i = 0; i < 16; ++i) next[i / 4] = next[i / 4] << 8 | hash[i];
    return next;
}
// The random numbers that follow a decision.
void Reseed() {
    RandomState next{};
    if (g_secret.empty()) {
        uint64_t state = static_cast<uint64_t>(g_match.seed) << 32 | g_decisions;
        for (uint32_t& word : next) word = Mix(state);
    } else {
        Bytes from = g_secret;
        for (int shift = 24; shift >= 0; shift -= 8) from.push_back(static_cast<uint8_t>(g_decisions >> shift));
        next = From(netplay::sha256(from.data(), from.size()));
    }
    Follow(next);
}
void KeepRandom(int mode) { g_log.random(g_decisions, mode, g_inStep ? ReadRandom() : g_rules); }

void Put32(Bytes& out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(value >> shift));
}
uint32_t Get32(const Bytes& in, std::size_t at) {
    return static_cast<uint32_t>(in[at]) << 24 | static_cast<uint32_t>(in[at + 1]) << 16 | static_cast<uint32_t>(in[at + 2]) << 8 | in[at + 3];
}

uint64_t DrawOf(int mode) { return static_cast<uint64_t>(g_decisions) << 16 | static_cast<uint32_t>(mode); }

// Shows this copy's part of a draw when it is due. Gives what was drawn once everybody's part is in.
std::optional<netplay::Hash> ResultOf(uint32_t number) {
    if (const auto part = g_fair.show(number)) {
        Bytes message{static_cast<uint8_t>(Kind::Part)};
        message.insert(message.end(), part->begin(), part->end());
        OnlineRoom::Send(kEveryone, message);
    }
    const auto result = g_fair.result(number);
    if (!result) {
        if (g_missing != number) g_waited = 0;
        g_missing = number;
        return std::nullopt;
    }
    g_missing.reset();
    return *result;
}

// Whether the draw is made. Then the random numbers follow from it, and from nothing else: a turn that is played again
// brings the same ones, whatever is decided before the draw this time.
bool Drawn(uint64_t draw) {
    const auto [known, fresh] = g_drawNumbers.try_emplace(draw, g_draws);
    if (fresh) ++g_draws;
    const auto result = ResultOf(known->second);
    if (!result) return false;
    g_secret.assign(result->begin(), result->end());
    Follow(From(*result));
    return true;
}

// On the host: a player whose part of a draw never comes can't hold up the others for good.
void WaitForParts() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    const Clock::time_point now = Clock::now();
    const double passed = std::min(std::chrono::duration<double>(now - last).count(), 0.25);    // not while the game stood still
    last = now;
    if (!g_missing || g_self != kHostId || g_alone || OnlineRoom::Paused()) return;
    if ((g_waited += passed) < kMostWaitForPart) return;
    g_waited = 0;
    for (const uint8_t player : g_fair.missing(*g_missing)) {
        if (player == g_self) continue;
        RT_LOG(RT_TAG_RUNTIME) << "Online: player " << int(player) << " did not take part in a draw" << std::endl;
        OnlineRoom::Remove(player);
    }
}

Bytes Write(const Match& match) {
    Bytes out{static_cast<uint8_t>(Kind::Start)};
    Put32(out, match.seed);
    for (const Match::Seat& seat : match.seats) out.insert(out.end(), {seat.owner, seat.character, seat.color});
    return out;
}
bool IsOlder(uint8_t attempt, uint8_t than) { return static_cast<int8_t>(attempt - than) < 0; }

bool Read(const Bytes& in, Match& match) {
    if (in.size() != 1 + 4 + 4 * 3) return false;
    match.seed = Get32(in, 1);
    std::size_t at = 5;
    for (Match::Seat& seat : match.seats) {
        seat = {in[at], in[at + 1], in[at + 2]};
        at += 3;
    }
    return Usable(match);
}

bool Watching() { return g_self == kEveryone; }

// The host keeps what somebody needs who starts to watch during this turn. Only for what the checks let through.
void Keep(uint8_t from, const Bytes& message) {
    const auto kind = static_cast<Kind>(message[0]);
    if (g_self != kHostId || g_since.size() >= kMostSince || message.size() > 1 + kDecisionSize + 8 || 
        (kind != Kind::Decision && kind != Kind::Closed && kind != Kind::Rolling && kind != Kind::Auction && kind != Kind::ExtraTime && kind != Kind::Audience)) return;
    g_since.emplace_back(from, message);
}
// To the other players and whoever watches.
void Tell(const Bytes& message) {
    Keep(kHostId, message);
    OnlineRoom::Send(kEveryone, message);
}
uint8_t AttemptOf(const Bytes& kept) { return static_cast<Kind>(kept[0]) == Kind::Auction ? kept[1] : kept.back(); }
// What was decided before this turn, or before it began again, is of no use any more.
void ForgetSince() {
    std::erase_if(g_since, [](const auto& kept) {
        const Bytes& message = kept.second;
        const auto kind = static_cast<Kind>(message[0]);
        const std::size_t number = kind == Kind::Rolling || kind == Kind::ExtraTime || kind == Kind::Audience ? 1 : kind == Kind::Auction ? 2 : 1 + kDecisionSize;
        const uint8_t attempt = AttemptOf(message);
        return message.size() < number + 4 || IsOlder(attempt, g_attempt) || (attempt == g_attempt && Get32(message, number) < g_decisions);
    });
}

// For tests that change the match.
const char* TestSwitch(const char* name) { return FsOnline::OnTestServer() ? std::getenv(name) : nullptr; }

bool Tracing() {
    static const bool on = std::getenv("FS_TEST_ONLINE_TRACE") != nullptr;
    return on;
}
std::string Hex(const uint8_t* data, std::size_t size) {
    std::string out;
    char text[4];
    for (std::size_t i = 0; i < size; ++i) {
        std::snprintf(text, sizeof text, "%02x%s", data[i], i % 4 == 3 ? " " : "");
        out += text;
    }
    return out;
}

std::deque<Sent>::iterator Next(std::deque<Sent>& queue, int player) {
    return std::find_if(queue.begin(), queue.end(), [player](const Sent& sent) { return sent.player() == player; });
}

uint32_t Seat(int player) { return Memory::Read32(kVolatileFlags) + kMatchSettings + kSeat + player * kSeatSize; }

// From now on the computer plays this seat, on the host's side.
void GiveToComputer(int player, bool here) {
    const uint32_t seat = Seat(player);
    Memory::Write8(seat + kSeatOwner, kHostId);
    if (here) return FsSeats::GiveAway(player);
    Memory::Write32(seat + kSeatCpu, 1);
    Memory::Write32(seat + kSeatCpuHere, 1);
    FsSeats::CloseShortcut(player);
}

// Nothing that this player sent counts from this decision on, and the computer plays for them. Every copy finds the same
// at the same decision, but a repair can come first on some of them. So this only holds until the turn is played again:
// if they are gone then, the seat goes to the computer once more, and otherwise the host never saw what was wrong.
void OutOfStep();
void RefuseMove(uint8_t owner) {
    if (owner >= g_refused.size()) return;
    // The computer players are the host's. It is more likely that this copy is out of step than that the host cheats.
    if (owner == kHostId && g_self != kHostId) return OutOfStep();
    g_refused[owner] = true;
    auto& queue = g_arrived[owner];
    queue.erase(std::remove_if(queue.begin(), queue.end(), [](const Sent& sent) { return !IsOlder(g_attempt, sent.attempt); }), queue.end());
    OnlineRoom::Refuse(owner);
}
void ForgetRefusals() {
    for (uint8_t seat = 0; seat < g_taken.size(); ++seat) {
        const uint8_t owner = std::exchange(g_taken[seat], kNobody);
        if (owner == kNobody) continue;
        Memory::Write8(Seat(seat) + kSeatOwner, owner);
        Memory::Write32(Seat(seat) + kSeatCpu, 0);
        Memory::Write32(Seat(seat) + kSeatCpuHere, 0);
        Memory::Write32(Seat(seat) + kSeatRemote, 1);
    }
    g_refused.fill(false);
    g_unconfirmed = 0;
}

bool Announced(uint8_t owner) {
    return owner < g_throws.size() && std::any_of(g_throws[owner].begin(), g_throws[owner].end(),
                                                  [](const Throw& said) { return said.attempt == g_attempt && said.number == g_decisions; });
}

// The decisions of whoever plays this seat. The seats change places when the turn order is drawn, which can happen
// later here than where the decision was made. So this is looked up when a decision is wanted, not when it comes in.
std::deque<Sent>* Queue(int player) {
    const uint8_t owner = Memory::Read8(Seat(player) + kSeatOwner);
    if (owner >= g_arrived.size() || owner == g_self) return nullptr;    // decided here, also when the room is gone
    // Everyone got the same messages before a player left, so everyone gives up the seat at the same decision.
    while (Next(g_arrived[owner], player) != g_arrived[owner].end() && IsOlder(Next(g_arrived[owner], player)->attempt, g_attempt))
        g_arrived[owner].erase(Next(g_arrived[owner], player));
    if ((g_left[owner] || g_refused[owner]) && Next(g_arrived[owner], player) == g_arrived[owner].end()) {
        if (g_refused[owner]) g_taken[static_cast<std::size_t>(player)] = owner;
        GiveToComputer(player, OnlineRoom::IsHost() || g_alone);
        return g_alone ? nullptr : &g_arrived[kHostId];
    }
    return &g_arrived[owner];
}

// Only what the game's font has, and nothing that its texts take for a command.
void WriteName(uint32_t at, const std::string& name) {
    constexpr uint32_t kMost = 10;
    uint32_t out = 0;
    for (std::size_t i = 0; i < name.size() && out < kMost; ++i) {
        uint32_t c = static_cast<uint8_t>(name[i]);
        if (c >= 0xC2 && c <= 0xC3 && i + 1 < name.size()) c = (c & 3) << 6 | (static_cast<uint8_t>(name[++i]) & 0x3F);
        else if (c >= 0x80) continue;
        if (c < 0x20 || (c >= 0x7F && c < 0xC0) || std::strchr("<>{}%\\", static_cast<int>(c)) != nullptr) continue;
        Memory::Write16(at + 2 * out++, static_cast<uint16_t>(c));
    }
    if (out == 0) Memory::Write16(at + 2 * out++, 'P');
    Memory::Write16(at + 2 * out, 0);
}

// A window has just gone. If it was closed from here, the others may need more presses for theirs, or fewer.
void WindowClosed() {
    if (g_pressed.mode() == g_mode) {
        Bytes message{static_cast<uint8_t>(Kind::Closed)};
        message.insert(message.end(), g_pressed.data, g_pressed.data + kDecisionSize);
        Put32(message, g_pressed.number);
        message.push_back(g_attempt);
        Tell(message);
    }
    g_pressed = {};
    for (auto& queue : g_arrived) {
        const auto other = std::find_if(queue.begin(), queue.end(), [](const Sent& sent) { return sent.mode() != g_mode; });
        const auto last = std::find_if(queue.begin(), other, [](const Sent& sent) { return sent.closes; });
        if (last != other) queue.erase(queue.begin(), last + 1);
    }
}

void ClearRoom() {
    OnlineAuction::Clear();
    g_audience.clear();
    g_audienceSent.reset();
    for (auto& queue : g_arrived) queue.clear();
    g_left.fill(false);
    g_refused.fill(false);
    g_unconfirmed = 0;
    g_taken.fill(kNobody);
    g_alone = false;
    g_sums.clear();
    g_check = 0;
    g_wentBack = false;
    g_theirSums.clear();
    g_setup.clear();
    std::vector<uint8_t> people;
    for (const Match::Seat& seat : g_match.seats)
        if (seat.owner < kNobody) people.push_back(seat.owner);
    if (std::find(people.begin(), people.end(), kHostId) == people.end()) people.push_back(kHostId);
    if (Watching()) g_fair.watch(people);
    else g_fair.begin(g_self, people);
    g_since.clear();
    g_concededThen = g_concededBefore = 0;
    g_following = g_begun = g_quitting = false;
    g_draws = 0;
    g_drawNumbers.clear();
    g_missing.reset();
    g_secret.clear();
    g_stopped = g_drawing = g_throwing = g_reseedAfter = false;
    g_throws = {};
    g_partMail = {};
    g_repairLater = false;
    g_turnStart = g_goBack = {};
    g_attempt = g_nextAttempt = 0;
    g_goingBack = g_repairAsked = false;
    g_stalled = 0;
    g_repairs.fill(0);
}

// The host sends the beginning of its turn to everybody, itself too.
void Repair() {
    if (g_goingBack) return;
    g_repairLater = g_turnStart.state.empty();
    if (g_repairLater) return;
    g_goBack = g_turnStart;
    g_nextAttempt = static_cast<uint8_t>(g_attempt + 1);
    g_goingBack = true;
    Bytes message{static_cast<uint8_t>(Kind::State), g_nextAttempt};
    Put(message, g_goBack);
    Tell(message);
}

void OutOfStep() {
    if (g_alone || g_goingBack || g_repairAsked || FsSeats::ConcededMatch()) return;
    if (Watching()) return OnlineWatch::OutOfStep();
    if (g_self == kHostId) return Repair();
    g_repairAsked = true;
    OnlineRoom::Send(kEveryone, {static_cast<uint8_t>(Kind::Repair), g_attempt});
}

// Between two frames of the match: puts the beginning of the host's turn in place of what is played here.
void GoBack(CpuContext* ctx, uint32_t progress) {
    const uint32_t manager = Memory::Read32(kManager);
    if (manager == 0 || Memory::Read32(manager + kArcadeGame) != 0) return;    // An arcade game has to end first.
    g_goingBack = g_repairAsked = false;
    g_attempt = g_nextAttempt;
    g_stalled = 0;
    g_log.back(g_goBack.decisions);
    if (const std::string problem = MatchState::Problem(g_goBack.state); !problem.empty()) {
        RT_LOG(RT_TAG_RUNTIME) << "Online: the host's match can't be used: " << problem << std::endl;
        return OnlineRoom::Leave("This game could not stay in step with the host's, so you left the room.");
    }
    ForgetRefusals();
    ForgetSince();
    const FsGuest::Stack stack(ctx);
    const bool following = std::exchange(g_following, false);
    if (following)
        if (const uint32_t menu = Memory::Read32(progress + kMenu); menu != 0) FsGuest::Call(ctx, 0x801EC7C8u, {menu});    // MenuWindowUI::Close
    // As Game::GameManager goes back when a console has left the original online mode.
    FsGuest::Call(ctx, 0x800CEEBCu, {manager});    // initBoard
    MatchState::Restore(ctx, g_goBack.state);
    Memory::Write8(FsMatchEntry::Settings() + kArcade, static_cast<uint8_t>(g_goBack.arcade));
    FsGuest::Call(ctx, 0x800BF238u, {progress});    // ResetAi
    FsGuest::Call(ctx, 0x800C07A0u, {progress});    // TurnRestoration
    FsSeats::TurnAgain();
    OnlineAuction::SetNew(g_goBack.auctionIsNew);
    g_rules = g_goBack.rules;
    g_secret = g_goBack.secret;
    g_decisions = g_goBack.decisions;
    g_draws = g_goBack.draws;
    g_drawNumbers.clear();
    g_arcadeGames = 0;
    g_missing.reset();
    // The players have all gone back, so the turn counts again for them. Whoever only watches joins their count.
    g_turn = following ? g_check : g_goBack.turn;
    g_wentBack = true;
    g_sums.resize(g_turn);
    g_mode = -1;
    g_begun = true;
    for (uint8_t seat = 0; seat < 4; ++seat)
        if ((g_concededBefore >> seat & 1) != 0) FsSeats::ConcedeNow(seat);
    g_concededBefore = 0;
    g_stopped = g_drawing = g_throwing = g_reseedAfter = false;
    g_pressed = {};
    OnlineTimer::TurnAgain(g_turn, g_attempt, !following);
    FsTrades::MatchStarting();    // counts the offers of this turn again
    if (following) {
        RT_LOG(RT_TAG_RUNTIME) << "Online: watching from the beginning of turn " << g_turn << std::endl;
        return;
    }
    RT_LOG(RT_TAG_RUNTIME) << "Online: back to the beginning of turn " << g_turn << " with the host" << std::endl;
    // Everybody sees this, because it is also what a host who changed their own match would bring about.
    OnlineRoom::Tell("The players' games no longer matched, so this turn starts again as the host has it.");
}

void CompareSums() {
    const auto known = [](const Sum& their) {
        if (IsOlder(their.attempt, g_attempt)) return true;
        if (their.attempt != g_attempt || their.turn >= g_sums.size()) return false;
        if (g_sums[their.turn] != their.sum) {
            RT_LOG(RT_TAG_RUNTIME) << "Online: out of step with player " << int(their.from) << " at turn " << their.turn << std::endl;
            if (their.from == kHostId) OutOfStep();
        }
        return true;
    };
    g_theirSums.erase(std::remove_if(g_theirSums.begin(), g_theirSums.end(), known), g_theirSums.end());
}

void SendAnchor() {
    Bytes message{static_cast<uint8_t>(Kind::Anchor)};
    message.insert(message.end(), g_fair.anchor().begin(), g_fair.anchor().end());
    Tell(message);
}

// The host's match, as chosen in the menus. The others take the places of computer players.
bool Offer(uint32_t settings) {
    const auto& players = OnlineRoom::Players();
    matchsetup::Setup setup = FsMatchSetup::Chosen();
    if (setup.moveSeconds != 0) {
        OnlineRoom::SetMoveSeconds(setup.moveSeconds);
        OnlineRoom::SetExtraTime(setup.extraSeconds, setup.extraEvery);
    }
    setup.moveSeconds = OnlineRoom::MoveSeconds();
    setup.extraSeconds = OnlineRoom::ExtraSeconds();
    setup.extraEvery = OnlineRoom::ExtraEvery();
    // Left out if it is Normal, which older versions of the game play too.
    if (!setup.chat && FsChatter::Get() != matchsetup::Chat::Normal) setup.chat = FsChatter::Get();
    std::string problem = matchsetup::check(setup);
    const std::string text = problem.empty() ? matchsetup::write(setup) : std::string();
    if (text.size() > kMostSetup) problem = "the board and the mods are too big";
    if (!problem.empty()) {
        RT_LOG(RT_TAG_RUNTIME) << "Online: this match can't be played with others: " << problem << std::endl;
        OnlineRoom::Leave("Your match couldn't be played with others, so the room is closed: " + problem);
        return false;
    }
    Match match;
    match.seed = ReadRandom()[0];
    uint8_t guest = 1;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t from = settings + kSeat + i * kSeatSize;
        if (Memory::Read32(from + kSeatUsed) == 0) continue;
        Match::Seat& seat = match.seats[i];
        const uint8_t character = Memory::Read8(from + kSeatCharacter);
        seat.character = character;
        seat.color = static_cast<uint8_t>(Memory::Read32(from + kSeatColor) % kColors);
        seat.owner = kComputer;
        if (Memory::Read32(from + kSeatCpu) == 0) {
            seat.owner = kHostId;
            continue;
        }
        while (guest < players.size() && players[guest].empty()) ++guest;
        if (guest < players.size()) seat.owner = guest++;
    }
    // A Mii stays on its own computer, and the others see a character that nobody else has.
    for (Match::Seat& seat : match.seats)
        while (seat.owner != kNobody && !OneEach(match, seat)) seat.character = seat.character < kCharacters - 1 ? seat.character + 1 : 0;
    g_match = match;
    for (std::size_t i = 0; i < g_names.size(); ++i) g_names[i] = match.seats[i].owner < kNobody ? players[match.seats[i].owner] : "";
    g_sentSetup = text;
    g_self = kHostId;
    g_speed = setup.speed;
    g_chat = setup.chat.value_or(matchsetup::Chat::Normal);
    ClearRoom();
    OnlineRoom::Lock(FsMatchSetup::BoardName(setup));
    OnlineRoom::MatchStarts();
    for (std::size_t at = 0; at < text.size(); at += kPiece) {
        const std::string piece = text.substr(at, kPiece);
        Bytes message{static_cast<uint8_t>(Kind::Setup)};
        message.insert(message.end(), piece.begin(), piece.end());
        Tell(message);
    }
    OnlineRoom::Send(kEveryone, Write(match));
    SendAnchor();
    return true;
}

bool InArcadeGame() {
    const uint32_t manager = Memory::Read32(kManager);
    return manager != 0 && Memory::Read32(manager + kArcadeGame) != 0;
}

// The seats in the order of play. The host's Miis are other characters to everybody else, so they come from g_match.
void KeepSeats() {
    ForgetSince();
    g_concededThen = 0;
    g_attemptThen = g_attempt;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t color = Memory::Read32(Seat(static_cast<int>(i)) + kSeatColor) % kColors;
        std::size_t first = i;
        for (std::size_t j = 0; j < 4; ++j)
            if (g_match.seats[j].owner != kNobody && g_match.seats[j].color == color) first = j;
        g_seatsThen[i] = g_match.seats[first];
        g_namesThen[i] = g_names[first];
        // Whoever left before this turn has no part in it any more.
        if (g_seatsThen[i].owner < kNobody && Memory::Read8(Seat(static_cast<int>(i)) + kSeatOwner) != g_seatsThen[i].owner) g_seatsThen[i].owner = kComputer;
        g_concededThen |= static_cast<uint8_t>(FsSeats::Conceded(static_cast<int>(i)) << i);
    }
}

// Who plays each seat, for the game.
void WriteSeats() {
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t seat = Seat(static_cast<int>(i));
        const uint8_t owner = g_match.seats[i].owner;
        if (owner == kNobody) continue;
        const bool cpu = owner == kComputer, here = (cpu ? kHostId : owner) == g_self;
        Memory::Write32(seat + kSeatCpu, cpu);
        Memory::Write32(seat + kSeatCpuHere, cpu);
        Memory::Write32(seat + kSeatRemote, !here);
        Memory::Write8(seat + kSeatOwner, cpu ? kHostId : owner);
        if (!g_names[i].empty() || !cpu) WriteName(seat + kSeatName, g_names[i]);
        Memory::Write32(seat + kSeatPort, here && !cpu ? 0 : 0xFFFFFFFFu);
    }
}

// On the other computers: the same match, made from nothing.
void Accept(CpuContext* ctx, uint32_t settings) {
    if (g_ownSettings.empty())
        for (uint32_t i = 0; i < kMatchSettingsSize; ++i) g_ownSettings.push_back(Memory::Read8(settings + i));
    std::array<FsMatchEntry::Seat, 4> seats;
    for (std::size_t i = 0; i < seats.size(); ++i) {
        const Match::Seat& from = g_match.seats[i];
        seats[i] = {from.owner != kNobody, from.owner < kNobody, from.character, from.color};
    }
    FsMatchEntry::Fill(ctx, seats);
}

void Count(int mode) {
    if (IsLoose(mode)) return;
    ++g_decisions;
    Reseed();
    KeepRandom(SharedLog::kAfterDecision);
    g_stopped = mode == kModeStop;
    g_lastDecision = mode;
    g_lastDecisionStep = g_steps;
    if (g_inStep) g_untouched = ReadRandom();
}

} // namespace

bool Playing() { return g_playing; }
bool FromTheStart() { return g_playing && g_fromTheStart; }
void LogEnds() {
    if (g_playing) g_log.end();
}
bool InMatch() { return g_playing || g_entering || g_startWaiting; }

std::optional<OnlineAuction::Now> Auction() {
    if (!g_playing || !g_inStep || g_mode != OnlineAuction::kMode) return std::nullopt;
    return OnlineAuction::Now{g_self == kHostId || g_alone, g_attempt, g_decisions};
}
void SendAuction(const Bytes& what) {
    Bytes message{static_cast<uint8_t>(Kind::Auction)};
    message.insert(message.end(), what.begin(), what.end());
    Tell(message);
}
// The host's computer players have drawn random numbers while they bid.
void AuctionOver() {
    Reseed();
    KeepRandom(OnlineAuction::kMode);
    g_log.bid(SharedLog::kAuctionOver, 0);
}
void BidCounts(int bidder, uint32_t price) {
    if (g_playing) g_log.bid(bidder, price);
}

bool CountsAudience() { return g_playing && (g_self == kHostId || g_alone); }
void SendAudienceVotes(uint32_t number, const FsAudience::Votes& votes) {
    const std::pair now{number, g_attempt};
    if (!CountsAudience() || g_audienceSent == now) return;
    g_audienceSent = now;
    g_audience[number] = votes;
    Bytes message{static_cast<uint8_t>(Kind::Audience)};
    Put32(message, g_decisions);
    Put32(message, number);
    for (const uint16_t each : votes) message.insert(message.end(), {static_cast<uint8_t>(each >> 8), static_cast<uint8_t>(each)});
    message.push_back(g_attempt);
    Tell(message);
}
std::optional<FsAudience::Votes> AudienceVotes(uint32_t number) {
    const auto found = g_audience.find(number);
    return found == g_audience.end() ? std::nullopt : std::optional(found->second);
}

int PlayerOf(int seat) {
    if (!g_playing || seat < 0 || seat >= 4 || Memory::Read32(Seat(seat) + kSeatCpuHere) != 0) return -1;
    const uint8_t owner = Memory::Read8(Seat(seat) + kSeatOwner);
    return owner < netplay::kMaxPlayers && !g_left[owner] ? owner : -1;
}

void Received(uint8_t from, const Bytes& data, uint32_t mail) {
    if (data.empty()) return;
    if (Tracing()) RT_LOG(RT_TAG_RUNTIME) << "Online: from " << int(from) << ": " << Hex(data.data() + 1, std::min<std::size_t>(data.size() - 1, 40)) << std::endl;
    const std::size_t size = data.size() - 1;
    if (from != kHostId && !g_playing && !g_startWaiting && OnlineRoom::Locked() && !OnlineRoom::IsHost() && !OnlineRoom::IsWatching()) {
        if (g_early.size() < kMostEarly) g_early.push_back({from, data, mail});
        return;
    }
    switch (static_cast<Kind>(data[0])) {
    case Kind::Start:
        if (from == kHostId && Watching() && (g_playing || g_entering)) return OnlineWatch::NextMatch();
        if (from != kHostId || g_playing || g_entering) break;
        if (Match match; Read(data, match)) {
            g_match = match;
            const auto setup = matchsetup::read(std::exchange(g_setup, {}));
            std::string problem = setup.setup ? "" : setup.error;
            if (problem.empty()) problem = FsMatchSetup::Use(*setup.setup, FsMatchSetup::From::NextMatch);
            if (!problem.empty()) {
                OnlineRoom::Leave("The host's match can't be played here: " + problem);
                return;
            }
            g_speed = setup.setup->speed;
            g_chat = setup.setup->chat.value_or(matchsetup::Chat::Normal);
        } else {
            OnlineRoom::Refuse(from);
            break;
        }
        for (std::size_t i = 0; i < g_names.size(); ++i)
            g_names[i] = g_match.seats[i].owner < kNobody ? OnlineRoom::Players()[g_match.seats[i].owner] : "";
        g_self = OnlineRoom::Self();
        ClearRoom();
        g_startWaiting = true;
        if (!Watching()) {
            OnlineRoom::MatchStarts();
            SendAnchor();
            for (const Early& early : std::exchange(g_early, {})) Received(early.from, early.message, early.number);
        }
        return;
    case Kind::Setup:
        if (from == kHostId && Watching() && (g_playing || g_entering)) return;
        if (from != kHostId || g_playing || g_entering || g_startWaiting || g_setup.size() + size > kMostSetup) break;
        g_setup.append(data.begin() + 1, data.end());
        return;
    case Kind::Decision:
    case Kind::Closed: {
        const bool closes = static_cast<Kind>(data[0]) == Kind::Closed;
        if (size != kDecisionSize + (closes ? 5 : 8)) break;
        Sent next;
        std::copy_n(data.begin() + 1, kDecisionSize, next.data);
        next.closes = closes;
        next.number = Get32(data, 1 + kDecisionSize);
        if (!closes) {
            const uint8_t* const more = data.data() + 1 + kDecisionSize + 4;
            next.concedes = (more[0] & kConcedes) != 0;
            next.time = {(more[0] & kTimeIsUp) != 0, static_cast<uint16_t>(more[1] << 8 | more[2]), (more[0] & kExtraTime) != 0};
        }
        next.attempt = data.back();
        next.mail = mail;
        if (from >= g_arrived.size() || (!g_playing && !g_startWaiting)) break;
        if (next.player() >= 4) return OnlineRoom::Refuse(from);
        if (g_arrived[from].size() >= kMostWaiting || (closes && !IsWindow(next.mode()))) return OnlineRoom::Refuse(from);
        if (IsOlder(next.attempt, g_attempt)) {
            // The turn began again meanwhile, but who gives up has given up.
            if (next.concedes && PlayerOf(next.player()) == from) FsSeats::ConcedeNow(next.player());
            return;
        }
        if (g_refused[from] && !IsOlder(g_attempt, next.attempt)) return;
        Keep(from, data);
        g_arrived[from].push_back(next);
        return;
    }
    case Kind::Check: {
        if (size != 13) break;
        if (g_theirSums.size() >= kMostWaiting) break;
        g_theirSums.push_back({data.back(), from, Get32(data, 1), static_cast<uint64_t>(Get32(data, 5)) << 32 | Get32(data, 9)});
        CompareSums();
        return;
    }
    case Kind::Anchor:
    case Kind::Part: {
        netplay::Hash hash;
        if (size != hash.size()) break;
        if (!g_playing && !g_startWaiting) return;
        std::copy(data.begin() + 1, data.end(), hash.begin());
        if (static_cast<Kind>(data[0]) == Kind::Anchor) {
            if (g_fair.anchored(from, hash)) return;
        } else {
            if (g_fair.shown(from, hash)) {
                g_partMail[from].push_back(mail);
                return;
            }
            if (g_fair.knows(from)) return OnlineRoom::Refuse(from);    // or the next draw would never be made
        }
        break;
    }
    case Kind::Rolling:
        if (size != 5 || from >= g_throws.size()) break;
        {
            auto& throws = g_throws[from];
            throws.erase(std::remove_if(throws.begin(), throws.end(), [](const Throw& said) {
                return IsOlder(said.attempt, g_attempt) || (said.attempt == g_attempt && said.number < g_decisions);
            }), throws.end());
            if (throws.size() >= kMostThrows) return OnlineRoom::Refuse(from);
            Keep(from, data);
            throws.push_back({Get32(data, 1), data[5], mail});
        }
        return;
    case Kind::ExtraTime:
        if (size != 10 || data[5] >= 4 || PlayerOf(data[5]) != from) break;
        if (!g_playing && !g_startWaiting) return;
        if (IsOlder(data[10], g_attempt)) return;
        if (!OnlineTimer::Extends(data[5], Get32(data, 6), data[10])) break;
        Keep(from, data);
        return;
    case Kind::Audience: {
        FsAudience::Votes votes;
        if (from != kHostId || g_self == kHostId || size != 9 + votes.size() * 2) break;
        if (!g_playing && !g_startWaiting) return;
        for (std::size_t i = 0; i < votes.size(); ++i) votes[i] = static_cast<uint16_t>(data[9 + i * 2] << 8 | data[10 + i * 2]);
        // A turn that begins again brings the same result once more.
        g_audience.try_emplace(Get32(data, 5), votes);
        if (g_audience.size() > kMostAudience) g_audience.erase(g_audience.begin());
        return;
    }
    case Kind::Auction:
        if (from != kHostId || g_self == kHostId || !OnlineAuction::Arrived(data.data() + 1, size, g_attempt)) break;
        return;
    case Kind::Repair:
        if (size != 1) break;
        if (g_self != kHostId || !g_playing) return;
        if (data[1] != g_attempt || g_goingBack || FsSeats::ConcededMatch()) return;
        if (++g_repairs[from] > kMostRepairs) return OnlineRoom::Remove(from);
        Repair();
        return;
    case Kind::State: {
        if (from != kHostId || g_self == kHostId || size < 1) break;
        if (!g_playing && !g_startWaiting) return;    // This player's match is over already.
        // Another one may be waiting in g_goBack already, so nothing goes in there before it is checked.
        TurnStart start;
        netplay::Reader in(data.data() + 2, data.size() - 2);
        if (!Take(in, start) || !IsOlder(g_attempt, data[1])) return OnlineRoom::Refuse(from);
        g_goBack = std::move(start);
        g_nextAttempt = data[1];
        g_goingBack = true;
        return;
    }
    }
    RT_LOG(RT_TAG_RUNTIME) << "Online: a message from player " << int(from) << " made no sense" << std::endl;
}

Bytes ForWatcher() {
    if (!g_playing || g_self != kHostId || g_alone || g_since.size() >= kMostSince) return {};
    CatchUp now;
    now.setup = g_sentSetup;
    now.match = g_match;
    now.names = g_names;
    for (std::size_t i = 0; i < g_left.size(); ++i) now.left |= static_cast<uint8_t>(g_left[i] << i);
    now.attempt = g_goingBack ? g_nextAttempt : g_attempt;
    const TurnStart& start = g_goingBack ? g_goBack : g_turnStart;
    now.draws = g_fair.standings(start.draws);
    for (const auto& kept : g_since)
        if (!IsOlder(AttemptOf(kept.second), now.attempt)) now.since.push_back(kept);
    if (start.state.empty()) return Write(now);
    now.start = start;
    now.match.seats = g_seatsThen;
    now.names = g_namesThen;
    now.conceded = g_concededThen;
    for (int i = 0; i < 4; ++i)    // also in a turn that began again since
        if (now.attempt != g_attemptThen && FsSeats::Conceded(i)) now.conceded |= static_cast<uint8_t>(1u << i);
    now.check = g_goingBack || g_wentBack ? start.turn : g_check;
    return Write(now);
}

Followed Follow(const Bytes& data, std::string& problem) {
    auto now = ReadCatchUp(data);
    if (!now) {
        problem = "The host sent something that this game can't use.";
        return Followed::No;
    }
    const bool again = g_playing || g_entering;    // The connection was lost for a while.
    const auto characters = [](const Match& match) {    // without their places, which the order of play changes
        std::multiset<uint8_t> all;
        for (const auto& seat : match.seats) if (seat.owner != kNobody) all.insert(seat.character);
        return all;
    };
    if (again && (now->match.seed != g_match.seed || characters(now->match) != characters(g_match))) {
        problem = "Another match has begun.";
        return Followed::No;
    }
    if (again && !now->start) return Followed::NotYet;
    if (!again) {
        auto setup = matchsetup::read(now->setup);
        problem = setup.setup ? "" : setup.error;
        // The seats are in their order by now.
        if (setup.setup && now->start) setup.setup->turnOrder = matchsetup::TurnOrder::AsPicked;
        if (problem.empty()) problem = FsMatchSetup::Use(*setup.setup, FsMatchSetup::From::NextMatch);
        if (!problem.empty()) {
            problem = "The host's match can't be played here: " + problem;
            return Followed::No;
        }
        g_speed = setup.setup->speed;
        g_chat = setup.setup->chat.value_or(matchsetup::Chat::Normal);
    }
    const bool begun = g_begun;
    g_match = now->match;
    g_names = now->names;
    g_self = kEveryone;
    ClearRoom();
    if (!g_fair.watch(now->start ? now->start->draws : 0, now->draws)) {
        problem = "The host sent something that this game can't use.";
        return Followed::No;
    }
    for (std::size_t i = 0; i < g_left.size(); ++i) g_left[i] = (now->left >> i & 1) != 0;
    g_attempt = g_nextAttempt = now->attempt;
    if (now->start) {
        g_goBack = std::move(*now->start);
        g_concededBefore = now->conceded;
        g_goingBack = g_following = true;
        g_check = now->check;
    }
    g_begun = again && begun;
    if (again && g_playing) WriteSeats();
    if (!again) g_startWaiting = true;
    for (const auto& [from, message] : now->since) Received(from, message, 0);
    return Followed::Yes;
}

bool Begun() { return g_begun; }
bool CanFollow() { return !g_playing || !InArcadeGame(); }

void PlayerLeft(uint8_t player, uint32_t number, bool extra) {
    if (player >= g_left.size()) return;
    g_left[player] = true;
    g_fair.left(player);
    if (!extra || !g_playing) return;
    RT_LOG(RT_TAG_RUNTIME) << "Online: some of what player " << int(player) << " did last never got to the host" << std::endl;
    if (!Watching()) {
        std::erase_if(g_arrived[player], [&](const Sent& sent) { return sent.mail >= number; });
        std::erase_if(g_throws[player], [&](const Throw& said) { return said.mail >= number; });
        std::erase_if(g_partMail[player], [&](uint32_t mail) { return mail >= number; });
        g_fair.cut(player, g_partMail[player].size());
    }
    OutOfStep();    // It may have been played here already.
}

// Whoever is left plays on against the computer.
void RoomLost() {
    if (!g_playing && !g_entering) g_startWaiting = false;
    if (!g_playing && !g_startWaiting) return;
    g_alone = true;
    g_left.fill(true);
    for (uint8_t i = 0; i < g_left.size(); ++i) g_fair.left(i);
}

void EveryFrame() {
    OnlineRoom::EveryFrame();
    if (!OnlineRoom::Locked()) g_early.clear();
    if (!g_playing) return;
    FsSeats::DuringArcade();
    OnlineTimer::EveryFrame();
    WaitForParts();
    std::size_t waiting = 0;
    for (const auto& queue : g_arrived)
        waiting += static_cast<std::size_t>(std::count_if(queue.begin(), queue.end(), [](const Sent& sent) { return !IsLoose(sent.mode()); }));
    FsSpeed::SetWaiting(waiting);
}

void InScene(uint32_t scene) {
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    if (g_playing || g_entering || flags == 0) return;
    if (!g_ownSettings.empty() && Memory::Read32(scene + kSceneNumber) == kMainMenu) {
        for (uint32_t i = 0; i < kMatchSettingsSize; ++i) Memory::Write8(flags + kMatchSettings + i, g_ownSettings[i]);
        g_ownSettings.clear();
    }
    if (!g_startWaiting) return;
    g_entering = true;
    FsMatchEntry::Request();
}

void MatchStarting(CpuContext* ctx) {
    g_playing = g_entering = false;
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    if (flags == 0) return;
    const bool host = OnlineRoom::IsHost() && (OnlineRoom::PlayerCount() >= 2 || !OnlineWatch::Names().empty()) && !FsTestPlay::Playing();
    if (!host && !g_startWaiting) return;
    g_startWaiting = false;
    const uint32_t settings = flags + kMatchSettings;
    if (host) {
        if (!Offer(settings)) return;
    } else {
        Accept(ctx, settings);
    }
    if (Tracing()) {
        Bytes all;
        for (uint32_t i = 0; i < kMatchSettingsSize; ++i) all.push_back(Memory::Read8(settings + i));
        RT_LOG(RT_TAG_RUNTIME) << "Online: settings " << Hex(all.data(), all.size()) << std::endl;
    }
    WriteSeats();
    g_decisions = g_turn = 0;
    g_concedes.fill(false);
    g_mode = -1;
    Reseed();
    WriteRandom(g_rules);    // Loading may draw some too.
    g_pressed = {};
    g_log.clear();
    g_fromTheStart = !g_following;
    FsSpeed::SetShared(g_speed);
    FsChatter::SetShared(g_chat);
    OnlineTimer::MatchStarting();
    g_playing = true;
    RT_LOG(RT_TAG_RUNTIME) << "Online: the match starts" << std::endl;
}

bool BeforeStep(CpuContext* ctx, uint32_t progress) {
    if (!g_playing) return true;
    // A test of a repair that comes while the computer is still leaving what a player had open.
    static bool repairs = TestSwitch("FS_TEST_ONLINE_REPAIR_LEAVING") != nullptr;
    if (repairs && g_self == kHostId && FsSeats::BacksOut()) {
        repairs = false;
        RT_LOG(RT_TAG_RUNTIME) << "Online: a repair in the middle of leaving, for a test" << std::endl;
        Repair();
    }
    if (OnlineWatch::WantsOut() && !g_quitting) {
        RoomLost();    // So that the computer can end an arcade game, which can't be left.
        g_goingBack = g_following = g_drawing = false;
        g_quitting = FsJump::LeaveMatch(ctx, progress, true);
    }
    if (g_quitting) return true;
    if (OnlineWatch::StandsStill() && !InArcadeGame() && g_begun) return false;
    if (g_following) {
        const uint32_t mode = Memory::Read32(progress + kProgressMode);
        if (!g_begun && mode != kModeTurnBegins + 1 && (mode != kModeTurnBegins || Memory::Read8(progress + kModeIsNew) == 0)) return true;
    }
    if (g_repairLater) Repair();
    if (g_goingBack) GoBack(ctx, progress);
    if (g_drawing && !Drawn(g_draw)) return false;
    if (std::exchange(g_drawing, false)) KeepRandom(g_mode);
    if (!FsAudience::Ready()) return false;
    g_pictures = ReadRandom();
    WriteRandom(g_rules);
    g_inStep = true;
    return true;
}

void Acts(CpuContext* ctx, uint32_t input) {
    // In Game::GameInputUI: the mode, what came in, and what is done, both as in Sent.
    constexpr uint32_t kMode = 8, kIn = 0xC, kAct = 0x28, kValue = 0x34, kDone = 0x3C;
    if (!g_playing) return;
    const uint8_t act = Memory::Read8(input + kAct), player = Memory::Read8(input + kAct + 1);
    if (player >= 4) return;
    // Menus, the card grid, districts, building and amounts run outside the step.
    if (Memory::Read32(Seat(player) + kSeatRemote) != 0 && !(OnlineMoves::InRange(input) && (!g_inStep || OnlineMoves::Allowed(ctx, input)))) {
        RT_LOG(RT_TAG_RUNTIME) << "Online: seat " << int(player) << " chose " << static_cast<int32_t>(Memory::Read32(input + kValue)) << " (" << int(act)
                               << ") in mode " << Memory::Read32(input + kMode) << ", which wasn't on offer" << std::endl;
        Memory::Write8(input + kAct, kActNone);
        Memory::Write8(input + kDone, 0);
        // Every copy finds the same at the same decision, so from here on the computer plays for them everywhere.
        return RefuseMove(Memory::Read8(Seat(player) + kSeatOwner));
    }
    if (!g_inStep) return;
    if (Memory::Read32(input + kMode) != static_cast<uint32_t>(kModeDice)) return;
    if (Memory::Read32(Seat(player) + kSeatRemote) != 0) {
        if (act != kActThrow) return;
        // Not what the message says, but what the same press gives here.
        g_wantedRoll = static_cast<int32_t>(Memory::Read32(input + kValue));
        Memory::Write8(input + kAct, kActStop);
        Drawn(g_draw);
        g_reseedAfter = true;
        return;
    }
    if (!g_throwing) {
        if (act != kActStop) return;
        g_throwing = true;
        for (uint32_t i = 0; i < g_press.size(); ++i) g_press[i] = Memory::Read8(input + kIn + i);
        Bytes message{static_cast<uint8_t>(Kind::Rolling)};
        Put32(message, g_decisions);
        message.push_back(g_attempt);
        Tell(message);
    }
    if (!Drawn(DrawOf(kModeDice))) {
        Memory::Write8(input + kAct, kActNone);
        Memory::Write8(input + kDone, 0);
        return;
    }
    g_throwing = false;
    for (uint32_t i = 0; i < g_press.size(); ++i) Memory::Write8(input + kIn + i, g_press[i]);
}

std::vector<uint8_t> CardsLeft(uint32_t board, uint32_t place, uint32_t* count) {
    if (place >= kPlaces) return {};
    if (static_cast<int8_t>(Memory::Read8(board + kPlaceOwner + place)) >= 0 || Memory::Read16(board + place * 2) != 0) return {};
    std::vector<uint8_t> left;
    for (uint32_t i = 0; i < kPlaces; ++i) left.push_back(Memory::Read8(board + kDeck + i));
    uint32_t taken = 0;
    for (uint32_t i = 0; i < kPlaces; ++i) {
        if (static_cast<int8_t>(Memory::Read8(board + kPlaceOwner + i)) < 0) continue;
        ++taken;
        const uint32_t card = Memory::Read16(board + i * 2);
        auto drawn = std::find(left.begin(), left.end(), card);
        // Some rules turn two of the cards into others when they are chosen.
        if (drawn == left.end() && card == 26) drawn = std::find(left.begin(), left.end(), 74);
        if (drawn == left.end() && card == 117) drawn = std::find(left.begin(), left.end(), 127);
        if (drawn != left.end()) left.erase(drawn);
    }
    if (count != nullptr) *count = taken;
    return left;
}

void HideCards() {
    for (uint32_t i = 0; i < kPlaces; ++i)
        if (static_cast<int8_t>(Memory::Read8(kCardBoard + kPlaceOwner + i)) < 0) Memory::Write16(kCardBoard + i * 2, 0);
}

void DrawCard(uint32_t board, uint32_t place) {
    if (!g_playing) return;
    uint32_t taken = 0;
    const std::vector<uint8_t> left = CardsLeft(board, place, &taken);
    if (left.empty()) return;
    // The grid is a task of its own, which runs outside the match's steps. So this can't use the match's random numbers,
    // which may have moved on differently elsewhere. It doesn't depend on the decisions either, or moving about on the
    // grid would bring another card.
    Bytes from = g_secret;
    Put32(from, g_match.seed);
    Put32(from, taken);
    from.push_back('c');
    uint32_t card = left[From(netplay::sha256(from.data(), from.size()))[0] % left.size()];
    // FS_TEST_ONLINE_CARD=NUMBER: always this one.
    if (static const char* const test = TestSwitch("FS_TEST_ONLINE_CARD"); test != nullptr) card = static_cast<uint32_t>(std::atoi(test));
    Memory::Write16(board + place * 2, static_cast<uint16_t>(card));
    g_log.card(card);
}

void TurnBegins(CpuContext* ctx) {
    if (!g_playing || !g_inStep) return;
    HideCards();
    g_log.turn(g_decisions);
    static bool drifted = false;
    if (static const char* const test = TestSwitch("FS_TEST_ONLINE_DRIFT"); test != nullptr && !drifted && g_turn == static_cast<uint32_t>(std::atoi(test))) {
        drifted = true;
        Memory::Write32(FsGuest::kPlayers + kCash, Memory::Read32(FsGuest::kPlayers + kCash) + 100);
    }
    g_drawNumbers.clear();
    g_arcadeGames = 0;
    if (g_turn != 0) g_check = g_turn - 1;
    g_turnStart = {g_turn, g_decisions, g_draws, ReadRandom(), static_cast<int8_t>(Memory::Read8(FsMatchEntry::Settings() + kArcade)), OnlineAuction::IsNew(),
                   g_secret, MatchState::Take(ctx)};
    if (g_self == kHostId) KeepSeats();
}

void ArcadeOpens() {
    if (!g_playing) return;
    // Not from the number of decisions: a player who gets the turn played again could make more of them, for another game.
    Bytes from = g_secret;
    Put32(from, g_match.seed);
    Put32(from, g_turn);
    Put32(from, g_arcadeGames++);
    from.push_back('a');
    g_arcadeDraw.reset();
    const netplay::Hash layout = netplay::sha256(from.data(), from.size());
    g_log.arcadeOpens(layout);
    OnlineArcade::Begin(layout);
}

std::optional<netplay::Hash> ArcadeDrawn() {
    // It leaves the match's own random numbers alone, because this runs outside the match's steps.
    if (!g_arcadeDraw) g_arcadeDraw = g_draws++;
    const auto result = ResultOf(*g_arcadeDraw);
    if (!result) return std::nullopt;
    Bytes from(result->begin(), result->end());
    Put32(from, g_match.seed);
    from.push_back('b');
    const netplay::Hash drawn = netplay::sha256(from.data(), from.size());
    g_log.arcadeChoice(drawn);
    return drawn;
}

void ArcadeEnds(uint32_t result) {
    OnlineArcade::End();
    if (g_playing) g_log.arcadeEnds();
    if (!g_playing || !Tracing()) return;
    Bytes all;
    for (uint32_t i = 0; i < kArcadeResultSize; ++i) all.push_back(Memory::Read8(result + i));
    RT_LOG(RT_TAG_RUNTIME) << "Online: arcade result " << Hex(all.data(), all.size()) << std::endl;
}

void ForTests(CpuContext* ctx, uint32_t progress, int mode, uint32_t turn) {
    // FS_TEST_ONLINE_ARCADE=TURN[,GAME]: from then on, every player goes to an arcade game instead of throwing the die:
    // each in its turn, or always GAME (0 to 3; 3 is the Slurpodrome).
    if (static const char* const test = TestSwitch("FS_TEST_ONLINE_ARCADE"); test != nullptr && mode == kModeDice && turn > static_cast<uint32_t>(std::atoi(test)) && turn != g_testedArcade) {
        g_testedArcade = turn;
        const char* const one = std::strchr(test, ',');
        Memory::Write8(FsMatchEntry::Settings() + kArcade, static_cast<uint8_t>((one != nullptr ? std::atoi(one + 1) : static_cast<int>(turn)) % 4));
        const FsGuest::Stack stack(ctx);
        FsGuest::Call(ctx, 0x800C08E8u, {progress, 123, 0xFFFFFFFFu, 0xFFFFFFFFu, 0});    // GameProgress::changeMode
    }
    // FS_TEST_ONLINE_AUCTION=TURN: from then on, a shop that nobody has is auctioned at the end of every turn.
    if (static const char* const test = TestSwitch("FS_TEST_ONLINE_AUCTION"); test != nullptr && mode == kModeDice && turn > static_cast<uint32_t>(std::atoi(test)) && turn != g_testedAuction) {
        g_testedAuction = turn;
        OnlineAuction::Hold(ctx, progress);
    }
    // FS_TEST_ONLINE_CARDS=TURN: the same with a venture card.
    if (static const char* const test = TestSwitch("FS_TEST_ONLINE_CARDS"); test != nullptr && mode == kModeDice && turn > static_cast<uint32_t>(std::atoi(test)) && turn != g_testedCards) {
        g_testedCards = turn;
        // Nobody has thrown the die, and one of the cards moves on by the last throw.
        if (Memory::Read32(FsGuest::kBoard + kLastRoll) == 0) Memory::Write32(FsGuest::kBoard + kLastRoll, 1 + turn % 6);
        const FsGuest::Stack stack(ctx);
        FsGuest::Call(ctx, 0x800C08E8u, {progress, 26, 0xFFFFFFFFu, 0xFFFFFFFFu, 0});    // GameProgress::changeMode
    }
}

void AfterStep(CpuContext* ctx, uint32_t progress) {
    if (!g_playing || !g_inStep) return;
    g_inStep = false;
    g_rules = ReadRandom();
    WriteRandom(g_pictures);
    if (std::exchange(g_reseedAfter, false)) {
        Reseed();
        KeepRandom(SharedLog::kAfterDecision);
        const int roll = static_cast<int32_t>(Memory::Read32(progress + kRoll));
        if (roll != g_wantedRoll) RT_LOG(RT_TAG_RUNTIME) << "Online: out of step, a roll of " << g_wantedRoll << " is " << roll << " here" << std::endl;
    }
    const int mode = static_cast<int>(Memory::Read32(progress + kProgressMode));
    if (Tracing() && g_rules != g_untouched) {
        RT_LOG(RT_TAG_RUNTIME) << "Online: drew in mode " << g_mode << ", now " << mode << ", after a decision in " << g_lastDecision
                               << (g_lastDecisionStep == g_steps ? " in the same step" : "") << std::endl;
        g_untouched = g_rules;
    }
    ++g_steps;
    if (mode == g_mode) return;
    if (Tracing())
        RT_LOG(RT_TAG_RUNTIME) << "Online: mode " << mode << " after " << g_decisions << " decisions, random " << g_rules[0] << std::endl;
    if (IsWindow(g_mode)) WindowClosed();
    g_mode = mode;
    if (std::exchange(g_stopped, false) || mode == kModeOrder) {
        g_drawing = true;
        g_draw = DrawOf(mode);
    }
    ForTests(ctx, progress, mode, g_turn);
    if (mode != kModeTurnBegins) return;
    g_begun = true;
    OnlineTimer::TurnBegins(g_turn, static_cast<int>(Memory::Read32(progress + kProgressCurrent)));
    if (std::exchange(g_wentBack, false)) g_check = g_turn;
    g_sums.push_back(MatchState::Hash(MatchState::Take(ctx)));
    CompareSums();
    Bytes message{static_cast<uint8_t>(Kind::Check)};
    Put32(message, g_turn++);
    Put32(message, static_cast<uint32_t>(g_sums.back() >> 32));
    Put32(message, static_cast<uint32_t>(g_sums.back()));
    message.push_back(g_attempt);
    Tell(message);
}

void UseExtraTime(int seat) {
    if (!g_playing || g_turn == 0 || !OnlineTimer::Extends(seat, g_turn - 1, g_attempt)) return;
    Bytes message{static_cast<uint8_t>(Kind::ExtraTime)};
    Put32(message, g_decisions);
    message.push_back(static_cast<uint8_t>(seat));
    Put32(message, g_turn - 1);
    message.push_back(g_attempt);
    Tell(message);
}

void Concede(int seat) { g_concedes.at(static_cast<size_t>(seat)) = true; }

void MatchEnding() {
    if (!g_playing) return;
    g_playing = g_inStep = g_quitting = g_following = false;
    g_since.clear();
    OnlineWatch::MatchEnding();
    FsSpeed::SetWaiting(0);
    FsSpeed::ClearShared();
    for (auto& queue : g_arrived) queue.clear();
    if (OnlineRoom::WantsPause()) OnlineRoom::WantPause(false);
    OnlineRoom::Unlock();
}

void Decided(uint32_t data) {
    if (!g_playing || g_following || g_quitting) return;
    Bytes message{static_cast<uint8_t>(Kind::Decision)};
    for (uint32_t i = 0; i < kDecisionSize; ++i) message.push_back(Memory::Read8(data + i));
    const uint8_t seat = message[6];
    const bool concedes = seat < g_concedes.size() && !IsLoose(message[1] << 8 | message[2]) && std::exchange(g_concedes[seat], false);
    if (concedes) FsSeats::ConcedeNow(seat);
    Put32(message, g_decisions);
    const OnlineTimer::Stamp time = OnlineTimer::For(seat);
    message.push_back(static_cast<uint8_t>((concedes ? kConcedes : 0) | (time.up ? kTimeIsUp : 0) | (time.extra ? kExtraTime : 0)));
    message.push_back(static_cast<uint8_t>(time.left >> 8));
    message.push_back(static_cast<uint8_t>(time.left));
    message.push_back(g_attempt);
    // A test of what the others do about a changed copy: this one says that it walked to the other end of the board.
    static const bool cheats = TestSwitch("FS_TEST_ONLINE_CHEAT") != nullptr;
    if (constexpr int kModeWalk = 8; cheats && (message[1] << 8 | message[2]) == kModeWalk && message[5] == kActStop)
        message[20] = static_cast<uint8_t>(Memory::Read32(FsGuest::kPlaceNum) - 1 - message[20]);
    // And one that sends a number far outside of every list, from each screen but the walk and the die.
    static const bool wild = TestSwitch("FS_TEST_ONLINE_WILD") != nullptr;
    if (const int sentMode = message[1] << 8 | message[2]; wild && sentMode != 8 && sentMode != kModeDice && sentMode != kModeOrder && message[5] != kActNone) {
        constexpr std::size_t at = 1 + 16;    // the value
        message[at] = 0x10;
        message[at + 1] = message[at + 2] = message[at + 3] = 0;
    }
    Tell(message);
    if (Tracing()) RT_LOG(RT_TAG_RUNTIME) << "Online: decided " << Hex(message.data() + 1, kDecisionSize) << std::endl;
    Sent sent;
    std::copy_n(message.begin() + 1, kDecisionSize, sent.data);
    sent.number = g_decisions;
    if (IsWindow(sent.mode())) g_pressed = sent;
    Count(sent.mode());
}

// Game::GameLog keeps a ring of entries: size, unused, and the decision. This makes it hold one.
namespace {
void Enter(uint32_t ring, const uint8_t* decision) {
    const uint32_t start = Memory::Read32(ring + 0x10);
    Memory::Write32(ring + 0x14, start + kDecisionSize + 8);
    Memory::Write32(ring + 0x18, start);
    Memory::Write32(start, kDecisionSize);
    Memory::Write32(start + 4, 0);
    for (uint32_t i = 0; i < kDecisionSize; ++i) Memory::Write8(start + 8 + i, decision[i]);
    Memory::Write32(ring + 0xC, 1);
}
} // namespace

// Makes the log hold the decision that is wanted, or none.
void Asked(uint32_t log, int mode, int player) {
    if (!g_playing || log == 0 || player < 0 || player >= 4) return;
    const uint32_t ring = Memory::Read32(log + 0x28);
    Memory::Write32(ring + 0xC, 0);
    if (g_following && !g_begun && IsWindow(mode)) {    // The players closed the signs before the first turn long ago.
        std::array<uint8_t, kDecisionSize> press{0, static_cast<uint8_t>(mode), 0, 0, kActStop, static_cast<uint8_t>(player)};
        press[10] = 0xFF;    // nothing chosen
        return Enter(ring, press.data());
    }
    if (g_following || g_quitting) return;
    const auto queue = Queue(player);
    if (queue == nullptr) return;
    if (mode == kModeDice && Announced(Memory::Read8(Seat(player) + kSeatOwner))) {
        g_draw = DrawOf(mode);
        if (!Drawn(g_draw)) return;
    }
    auto next = Next(*queue, player);
    // What was meant for a window that is gone here, perhaps an earlier one of the same kind.
    while (next != queue->end() && IsLoose(next->mode()) && (next->mode() != mode || next->number < g_decisions)) {
        queue->erase(next);
        next = Next(*queue, player);
    }
    // Whoever concedes last still leaves the menu before the match ends there, and here it has ended already.
    while (FsSeats::ConcededMatch() && next != queue->end() && next->mode() != mode && next->mode() != kModeVictory) {
        queue->erase(next);
        next = Next(*queue, player);
    }
    if (next == queue->end() || next->attempt != g_attempt) {
        // Refused here, but the host still lets them play: then this copy is the one that is out of step.
        const uint8_t owner = g_taken[static_cast<std::size_t>(player)];
        if (g_self != kHostId && owner < g_left.size() && !g_left[owner] && ++g_unconfirmed == kVerdict) OutOfStep();
        return;
    }
    if (IsLoose(next->mode()) && next->number > g_decisions) return;    // for the next window, which they have open already
    if (next->mode() != mode) {
        // They have decided something else, so their match is another one, and nothing would ever go on.
        // Whoever has seen the end of an auction first can be a decision ahead without that.
        if (next->number > g_decisions || ++g_stalled != (mode == OnlineAuction::kMode ? kAuctionPatience : kPatience)) return;
        const uint8_t owner = Memory::Read8(Seat(player) + kSeatOwner);
        if (g_self == kHostId && !g_goingBack && owner < g_repairs.size() && ++g_repairs[owner] > kMostRepairs) OnlineRoom::Remove(owner);
        return OutOfStep();    // also without them: what they sent is dropped with the turn
    }
    g_stalled = 0;
    if (mode == kModeDice) {
        const uint8_t owner = Memory::Read8(Seat(player) + kSeatOwner);
        const bool announced = Announced(owner), throws = next->data[4] == kActThrow;
        if (announced != throws) {    // a roll that they made up, or one that they didn't like
            RT_LOG(RT_TAG_RUNTIME) << "Online: player " << int(owner) << " did not throw the die as announced" << std::endl;
            return RefuseMove(owner);
        }
    }
    Enter(ring, next->data);
}

void Taken(int player) {
    if (!g_playing || g_following || player < 0 || player >= 4) return;
    const auto queue = Queue(player);
    if (queue == nullptr) return;
    const auto next = Next(*queue, player);
    if (next == queue->end()) return;
    if (Tracing()) RT_LOG(RT_TAG_RUNTIME) << "Online: took " << Hex(next->data, kDecisionSize) << std::endl;
    const int mode = next->mode();
    if (!IsLoose(mode) && next->number != g_decisions && !FsSeats::ConcededMatch())
        RT_LOG(RT_TAG_RUNTIME) << "Online: out of step, decision " << next->number << " came as " << g_decisions << std::endl;
    if (next->concedes) FsSeats::ConcedeNow(player);
    OnlineTimer::Took(player, next->time, !IsLoose(mode));
    if (!next->closes) queue->erase(next);
    Count(mode);
}

} // namespace OnlineMatch

// Game::TurnRestoration::MemoryBoard(): the game keeps the match as it is before each turn.
extern "C" void FS_KeepTurnStart(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80267288u);
    (*next)(ctx);
    OnlineMatch::TurnBegins(ctx);
    SharedReplay::TurnBegins();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0267288, FS_KeepTurnStart, "FS_KeepTurnStart");

// Game::GameInputUI::ProcVirtualKey(): turns a press, or what arrived, into what the player does now.
extern "C" void FS_PlayerActs(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80097098u);
    const uint32_t input = ctx->gpr[3];
    if (OnlineMatch::Playing()) OnlineTimer::Looks(input);
    (*next)(ctx);
    OnlineMatch::Acts(ctx, input);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0097098, FS_PlayerActs, "FS_PlayerActs");

// Gm_ChanceBoard::Select(column, row, player, card): what is under a venture card is drawn as it is chosen, so that no
// computer knows it before.
extern "C" void FS_DrawCard(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009C0A4u);
    if (ctx->gpr[7] == 0) {
        OnlineMatch::DrawCard(ctx->gpr[3], ctx->gpr[4] + ctx->gpr[5] * 8);
        SharedReplay::DrawCard(ctx->gpr[3], ctx->gpr[4] + ctx->gpr[5] * 8);
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009C0A4, FS_DrawCard, "FS_DrawCard");

// Game::MGBase::MGBase(parent): an arcade game opens.
extern "C" void FS_ArcadeOpens(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C9CD4u);
    FsSeats::ArcadeOpens();
    (*next)(ctx);
    if (OnlineMatch::Playing()) OnlineMatch::ArcadeOpens();
    else Replay::ArcadeOpens();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C9CD4, FS_ArcadeOpens, "FS_ArcadeOpens");
