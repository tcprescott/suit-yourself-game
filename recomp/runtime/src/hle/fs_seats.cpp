// Lets a player leave their seat to the computer at any moment, take it back, or concede.
//
// The game has most of this for its online mode. In the turn menu, under Other, "Out for lunch" hands the seat over;
// the game calls it relief. PlayerInfo +0x54 then says "computer" while +0x58 still says the seat is a person's.
// GameProgress +0x1BC is 1 while the stand-in backs out of what the player had open, by pressing cancel, and 2 once
// it decides by itself. Every step of a turn asks the computer players for their choice, also in a person's turn, so
// an answer that is due can simply be taken from there. What is new here is doing it from outside the turn menu, for
// any seat and at any moment, one decision at a time, and conceding.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>
#include <toml.hpp>

#include "abi_bridge.h"
#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_match_log.h"
#include "fs_mods_shared.h"
#include "fs_online.h"
#include "fs_online_match.h"
#include "fs_online_moves.h"
#include "fs_party.h"
#include "fs_saved_matches.h"
#include "fs_seats.h"
#include "fs_trades.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace FsSeats {
namespace {
using FsGuest::Call;
using FsMods::PlayerAddress;

constexpr int kSeats = 4;

// Flag::Volatile keeps the match settings, with a PlayerInfo for each seat.
constexpr uint32_t kVolatileFlags = 0x8081727C, kPlayerInfo = 0x214 + 4, kPlayerInfoSize = 0x84;
constexpr uint32_t kPresent = 0, kControl = 0x54, kFromTheStart = 0x58, kElsewhere = 0x5C, kController = 0x60;
constexpr uint32_t kByPerson = 0, kByComputer = 1;

constexpr uint32_t kProgress = 0x80817708;    // Game::GameProgress, during a match
constexpr uint32_t kManager = 0x28, kMode = 0x38, kModeIsNew = 0x70, kRelief = 0x1BC, kReliefBack = 0x1C0, kMenu = 0x314,
                   kSign = 0x400, kCurrent = 0x408, kAsked = 0x40C, kWinner = 0x410;
constexpr uint32_t kModeTable = 0x80413470, kModeSize = 0x24, kModeAsksOther = 8;
constexpr uint32_t kReliefBacksOut = 1;
// Game::PlayerStatusUI, the panel in the corner, and Game::ButtonHelpUI with the button that opens a card there.
constexpr uint32_t kPlayerPanel = 0x348, kPanelShortcut = 0x4A60, kButtonHelp = 0x3A0, kPanelButton = 0x234 + 3 * 4;
constexpr uint32_t kRanking = 0x571C;    // Gm::Board: the seats, the best first

// Gm::Player
constexpr uint32_t kTurns = 0x404, kBankruptTurn = 0x464, kActive = 0x470, kGoal = 0x471;

// The steps of a match, Game::EN_PROGRESS_MODE.
enum Mode : uint32_t {
    kTurnBegins = 0x03,
    kTurnMenu = 0x04,
    kThrowDice = 0x05,
    kDiceRolls = 0x06,
    kWalkStarts = 0x07,
    kWalk = 0x08,
    kStopHere = 0x09,
    kSellStock = 0x51,
    kSellStockFirst = 0x58,
    kSellStockLast = 0x5C,
    kMenuFirst = 0x5E,
    kReliefMenu = 0x60,
    kMenuLast = 0x6B,
    kLookAround = 0x7A,
    kAuctionFirst = 0x7B,
    kArcadeOpens = 0x7B,
    kArcadeOpen = 0x7C,
    kAuctionLast = 0x7D,
    kTurnEnds = 0x7E,
    kTurnEnded = 0x7F,
    kVictory = 0x75,
    kVictoryLast = 0x76,
    kDealFirst = 0x87,
    kDealLast = 0xAE,
    kArcadeFirst = 0xB3,
    kArcadeLast = 0xB4,
    kMatchOver = 0xB5,
};
bool Between(uint32_t mode, uint32_t first, uint32_t last) { return mode >= first && mode <= last; }

// Steps that a player starts and can cancel. The computer has no plan for these, so it goes back to where it has one.
bool CanCancel(uint32_t mode) {
    return mode == kThrowDice || mode == kWalk || mode == kStopHere || mode == kSellStock || mode == kLookAround ||
           Between(mode, kSellStockFirst, kSellStockLast) || Between(mode, kMenuFirst, kMenuLast) || Between(mode, kDealFirst, kDealLast);
}
// Steps in which several seats decide, or a small program of its own runs, that remember who plays each seat.
bool Shared(uint32_t mode) {
    return Between(mode, kAuctionFirst, kAuctionLast) || Between(mode, kDealFirst, kDealLast) || Between(mode, kArcadeFirst, kArcadeLast);
}

struct Seat {
    enum class Wish { None, HandOver, TakeBack, Once, Turn, Concede };
    Wish wish = Wish::None;      // asked for and not done yet
    bool standIn = false;
    bool returns = false;        // goes back at the next chance
    bool once = false;           // only the decision that was due
    uint32_t onceMode = 0;
    bool forTurn = false;        // only the turn that is played
    uint32_t turn = 0;
    bool presses = false;        // in an online arcade game, see PlaysArcade
    bool givenAway = false;      // for good: its player has left an online match
    bool conceded = false;
    uint32_t concededTurn = 0;
    std::array<uint32_t, 4> before{};    // control, from the start, elsewhere, controller
};
constexpr std::array<uint32_t, 4> kKept = {kControl, kFromTheStart, kElsewhere, kController};

std::array<Seat, kSeats> g_seats;
bool g_finished = false;                 // the match was ended because players conceded
uint32_t g_moreRows = 0;                // the Other menu is being filled
bool g_asksToConcede = false;            // the question on screen is about conceding

// How long a stand-in has been asked for the same thing, see FS_StandInIsAsked.
struct Stuck {
    std::array<uint32_t, 5> at{};    // seat, its turn, step of the match, squares left to walk, and how often a step has begun
    double seconds = 0;
    int presses = 0;
    uint32_t pressedIn = 0;              // the frame of the last press, which every part of the screen gets, and what it was
    uint8_t act = 0;
    uint32_t value = 0;
    std::array<uint8_t, 256> backs{};    // in this turn, by step: how often it went back from there
    bool gaveUp = false;                 // it went back from the pick for a venture card, which asks if that is meant
};
Stuck g_stuck;
uint32_t g_steps = 0;                    // that have begun in this match
uint32_t g_frame = 0;

int g_backsOut = -1;                     // a seat that was given away and is still leaving what its player had open
uint32_t g_itsController = 0;

uint32_t Info(int seat) {
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    return flags == 0 ? 0 : flags + kPlayerInfo + static_cast<uint32_t>(seat) * kPlayerInfoSize;
}
bool Taken(int seat) {
    if (seat < 0 || seat >= kSeats || Memory::Read32(kProgress) == 0) return false;
    const uint32_t info = Info(seat);
    return info != 0 && Memory::Read32(info + kPresent) != 0;
}
// A computer player from the start, which nobody can take over.
bool AlwaysComputer(int seat) { return !g_seats[static_cast<size_t>(seat)].standIn && Memory::Read32(Info(seat) + kFromTheStart) != 0; }

int Asked(uint32_t progress) {
    const uint32_t mode = Memory::Read32(progress + kMode);
    const bool other = Memory::Read32(kModeTable + mode * kModeSize + kModeAsksOther) != 0;
    return static_cast<int>(Memory::Read32(progress + (other ? kAsked : kCurrent)));
}

// Opens the game's "Out for lunch" sign, which it otherwise does as a turn begins. Game::ReliefUI counts who opened it.
constexpr uint32_t kSignOpened = 0x30, kSignState = 0x34;
void ShowSign(CpuContext* ctx, uint32_t progress) {
    const uint32_t sign = Memory::Read32(progress + kSign);
    if (sign == 0 || static_cast<int32_t>(Memory::Read32(sign + kSignOpened)) > 0) return;
    const FsGuest::Stack stack(ctx);
    Call(ctx, Memory::Read32(Memory::Read32(sign + kSignState) + 8), {sign + kSignState});
}

// An arcade game opens other windows for a computer player than for a person. The other machines of an online match
// still have the person's open, and would wait for presses that never come. So the computer doesn't take the seat there,
// but presses the person's buttons.
bool InArcade(uint32_t progress) { return Between(Memory::Read32(progress + kMode), kArcadeOpens, kArcadeOpen); }
void PlaysArcade(int number) {
    Seat& seat = g_seats[static_cast<size_t>(number)];
    if (!seat.standIn || !OnlineMatch::Playing()) return;
    seat.presses = true;
    Memory::Write32(Info(number) + kControl, kByPerson);
}

void SitDown(uint32_t progress, int number, bool once) {
    Seat& seat = g_seats[static_cast<size_t>(number)];
    const uint32_t info = Info(number), mode = Memory::Read32(progress + kMode);
    const int current = static_cast<int>(Memory::Read32(progress + kCurrent));
    seat.returns = false;
    if (seat.standIn) {
        if (!once) seat.once = seat.forTurn = false;
        return;
    }
    for (size_t i = 0; i < kKept.size(); ++i) seat.before[i] = Memory::Read32(info + kKept[i]);
    seat.standIn = true;
    seat.once = once;
    seat.onceMode = mode;
    Memory::Write32(info + kControl, kByComputer);
    Memory::Write32(info + kElsewhere, 0);
    // The game backs out of a menu only for a seat that has a controller here.
    if (static_cast<int32_t>(Memory::Read32(info + kController)) < 0) Memory::Write32(info + kController, 0);
    if (number == current && CanCancel(mode)) Memory::Write32(progress + kRelief, kReliefBacksOut);
    if (InArcade(progress)) PlaysArcade(number);
}

void SitDownForTurn(uint32_t progress, int number) {
    SitDown(progress, number, false);
    g_seats[static_cast<size_t>(number)].forTurn = true;
    g_seats[static_cast<size_t>(number)].turn = Memory::Read32(PlayerAddress(number) + kTurns);
}

// Whether the seat can go back to its player now.
bool CanStandUp(uint32_t progress, int number) {
    const uint32_t mode = Memory::Read32(progress + kMode);
    if (Memory::Read32(progress + kRelief) == kReliefBacksOut) return false;
    if (number != static_cast<int>(Memory::Read32(progress + kCurrent))) return !Shared(mode);
    return mode == kTurnBegins || mode == kTurnMenu;
}

void StandUp(uint32_t progress, int number) {
    Seat& seat = g_seats[static_cast<size_t>(number)];
    for (size_t i = 0; i < kKept.size(); ++i) Memory::Write32(Info(number) + kKept[i], seat.before[i]);
    seat.standIn = seat.returns = seat.once = seat.forTurn = seat.presses = false;
    Memory::Write32(progress + kReliefBack + static_cast<uint32_t>(number) * 4, 0);
    if (number == static_cast<int>(Memory::Read32(progress + kCurrent))) Memory::Write32(progress + kRelief, 0);
    MatchLog::Event("take_back", {{"player", number}});
}

// Whether the one decision has been made: the game has gone on to something else that the player should decide.
bool OnceDone(uint32_t progress, const Seat& seat) {
    if (Memory::Read8(progress + kModeIsNew) == 0 || Memory::Read32(progress + kRelief) == kReliefBacksOut) return false;
    const uint32_t mode = Memory::Read32(progress + kMode);
    if (mode == seat.onceMode) return false;
    const auto rolling = [](uint32_t m) { return Between(m, kTurnBegins, kWalkStarts) || Between(m, kSellStock, kMenuLast) || m == kLookAround; };
    const auto walking = [](uint32_t m) { return Between(m, kWalkStarts, kStopHere); };
    if (Shared(mode)) return false;
    if (rolling(seat.onceMode)) return !rolling(mode);
    if (walking(seat.onceMode)) return !walking(mode) && !rolling(mode);
    return true;
}

int Best(CpuContext* ctx) {
    // As the game ranks them, which also settles who is ahead when two have the same net worth.
    const FsGuest::Stack stack(ctx);
    Call(ctx, 0x80083210, {FsMods::kBoard, 1});    // Gm::Board::CalcRanking
    for (int place = 0; place < kSeats; ++place) {
        const int i = static_cast<int32_t>(Memory::Read32(FsMods::kBoard + kRanking + static_cast<uint32_t>(place) * 4));
        if (i < 0 || i >= kSeats || !Taken(i) || g_seats[static_cast<size_t>(i)].conceded) continue;
        const uint32_t player = PlayerAddress(i);
        if (Memory::Read8(player + kActive) != 0 && static_cast<int32_t>(Memory::Read32(player + kBankruptTurn)) <= 0) return i;
    }
    return -1;
}

bool NobodyLeftToPlay() {
    int players = 0, people = 0;
    bool any = false;
    for (int i = 0; i < kSeats; ++i) {
        if (!Taken(i)) continue;
        if (g_seats[static_cast<size_t>(i)].conceded) {
            any = true;
            continue;
        }
        if (static_cast<int32_t>(Memory::Read32(PlayerAddress(i) + kBankruptTurn)) > 0) continue;
        ++players;
        if (!AlwaysComputer(i)) ++people;
    }
    return any && (players < 2 || people == 0);
}

// Ends the match the way the game does when somebody has won: the winner's cheer, then the results.
void Finish(CpuContext* ctx, uint32_t progress) {
    const uint32_t mode = Memory::Read32(progress + kMode);
    const bool fresh = Memory::Read8(progress + kModeIsNew) != 0;
    if (Between(mode, kVictory, kVictoryLast) || mode == kMatchOver) {
        g_finished = true;
        return;
    }
    if (mode != kTurnMenu && !(fresh && (mode == kTurnBegins || mode == kThrowDice || mode == kWalkStarts || mode == kTurnEnds))) return;
    g_finished = true;
    const int winner = Best(ctx);
    MatchLog::Event("concede_ends", {{"player", winner}});
    const FsGuest::Stack stack(ctx);
    if (const uint32_t menu = Memory::Read32(progress + kMenu); menu != 0) Call(ctx, 0x801EC7C8, {menu});    // MenuWindowUI::Close
    Memory::Write32(Memory::Read32(progress + kManager) + 0x4A4, 2);
    if (winner < 0) {
        Call(ctx, 0x800C08E8, {progress, kMatchOver, ~0u, ~0u, 0});    // GameProgress::changeMode
        return;
    }
    // The victory waits for a player to say OK, which a stand-in that is still backing out never does.
    Memory::Write32(progress + kRelief, 0);
    Memory::Write32(progress + kWinner, static_cast<uint32_t>(winner));
    Call(ctx, 0x800C168C, {progress, static_cast<uint32_t>(winner)});  // CalcCharaStandPos
    Call(ctx, 0x800C08E8, {progress, kVictory, kMatchOver, ~0u, 0});
}

// ---- offers to trade ----

// A computer player may offer somebody a trade in each of its turns, and only remembers its last three offers. So
// between two offers to the same person it can wait a while. Off unless the player wants it, as in the original.
constexpr const char* kSection = "computer_players";
constexpr int kWaits = 5, kLongestWait = 99;
int g_turnsBetweenOffers = 0;
bool g_loaded = false;
std::array<std::array<int32_t, kSeats>, kSeats> g_lastOffer;    // [from][to]: the turn, or below 0

void Load() {
    if (g_loaded) return;
    g_loaded = true;
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        g_turnsBetweenOffers = std::clamp(toml::find_or(file, kSection, "turns_between_offers", 0), 0, kLongestWait);
    } catch (const std::exception&) {
        g_turnsBetweenOffers = 0;
    }
}

constexpr uint32_t kOffersTrade = 4;    // what Ai::Command says for one

bool MayOffer(uint32_t ai, uint32_t command) {
    const int from = FsMods::PlayerAt(Memory::Read32(ai));
    if (from < 0 || from >= kSeats) return true;
    int to = -1;
    for (const uint32_t at : {0x10u, 0x14u, 0x18u, 0x1Cu}) {
        const uint32_t square = Memory::Read32(command + at);
        if (square >= Memory::Read32(FsGuest::kPlaceNum)) continue;
        const int owner = static_cast<int8_t>(Memory::Read8(FsGuest::kPlaces + square * FsGuest::kPlaceSize + 0x20));
        if (owner >= 0 && owner < kSeats && owner != from) to = owner;
    }
    if (to >= 0 && !FsTrades::MayOffer(from, to)) return false;
    if (g_turnsBetweenOffers == 0 || to < 0 || Memory::Read32(Info(to) + kControl) == kByComputer) return true;    // they answer at once
    const auto turn = static_cast<int32_t>(Memory::Read32(PlayerAddress(from) + kTurns));
    int32_t& last = g_lastOffer[static_cast<size_t>(from)][static_cast<size_t>(to)];
    if (last >= 0 && turn < last + g_turnsBetweenOffers && turn >= last) return false;
    last = turn;
    return true;
}

// ---- words ----

struct Words {
    const char* language;
    const char* concede;
    const char* question;
};
constexpr std::array<Words, 5> kWords = {{
    {"en", "Concede", "Give up this match? The computer plays on for you, and you come last."},
    {"fr", "Abandonner", "Abandonner la partie ? L'ordinateur jouera à ta place et tu finiras à la dernière place."},
    {"es", "Rendirse", "¿Te rindes? El ordenador jugará por ti y quedarás en último lugar."},
    {"de", "Aufgeben", "Diese Partie aufgeben? Der Computer spielt für dich weiter und du wirst Letzter."},
    {"it", "Arrenditi", "Vuoi arrenderti? Il computer giocherà al posto tuo e arriverai ultimo."},
}};
const Words& Text() {
    const std::string language = FsGuest::Language();
    for (const Words& words : kWords)
        if (language == words.language) return words;
    return kWords[0];
}

// ---- for tests ----

// With FS_TEST_SEATS=1, a test asks for changes by writing 1 + the seat + 16 times the wish into memory that the game
// doesn't know of. It is cleared once done.
void TakeTestWish() {
    static const bool on = std::getenv("FS_TEST_SEATS") != nullptr;
    constexpr uint32_t kTestWish = 0x81880000;
    if (!on) return;
    const uint32_t word = Memory::Read32(kTestWish);
    if (word == 0) return;
    Memory::Write32(kTestWish, 0);
    if (OnlineMatch::Playing() && !FsOnline::OnTestServer()) return;
    const int seat = static_cast<int>((word - 1) & 15);
    switch ((word - 1) >> 4) {
    case 1: HandOver(seat); break;
    case 2: TakeBack(seat); break;
    case 3: DecideOnce(seat); break;
    case 4: Concede(seat); break;
    case 5: FinishTurn(seat); break;
    default: break;
    }
}

// ---- the window ----

// What the window shows and asks. It may be drawn on another thread than the game's.
struct Row {
    bool present = false;
    std::string name;
    Plays plays = Plays::Nobody;
    bool changing = false;
};
std::mutex g_lock;
std::array<Row, kSeats> g_rows;
std::array<Seat::Wish, kSeats> g_clicked{};
bool g_match = false;

void Share() {
    const std::lock_guard lock(g_lock);
    g_match = true;
    for (int i = 0; i < kSeats; ++i) {
        const auto n = static_cast<size_t>(i);
        if (g_clicked[n] != Seat::Wish::None) {
            const Seat::Wish wish = g_clicked[n];
            g_clicked[n] = Seat::Wish::None;
            if (wish == Seat::Wish::HandOver) HandOver(i);
            if (wish == Seat::Wish::TakeBack) TakeBack(i);
            if (wish == Seat::Wish::Concede) Concede(i);
        }
        Row& row = g_rows[n];
        row.present = Taken(i);
        if (!row.present) continue;
        row.plays = Who(i);
        row.changing = g_seats[n].wish != Seat::Wish::None || g_seats[n].returns;
        if (row.name.empty()) row.name = MatchLog::PlayerName(i);
    }
}

} // namespace

Plays Who(int seat) {
    if (!Taken(seat)) return Plays::Nobody;
    const Seat& s = g_seats[static_cast<size_t>(seat)];
    if (Memory::Read32(Info(seat) + kElsewhere) != 0) return s.conceded ? Plays::Conceded : Plays::Elsewhere;
    if (AlwaysComputer(seat)) return Plays::Computer;
    if (s.conceded) return Plays::Conceded;
    return s.presses || Memory::Read32(Info(seat) + kControl) == kByComputer ? Plays::StandIn : Plays::Person;
}

bool HandOver(int seat) {
    if (!Taken(seat) || AlwaysComputer(seat)) return false;
    g_seats[static_cast<size_t>(seat)].wish = Seat::Wish::HandOver;
    return true;
}

bool TakeBack(int seat) {
    if (!Taken(seat) || g_seats[static_cast<size_t>(seat)].conceded || g_seats[static_cast<size_t>(seat)].forTurn || AlwaysComputer(seat)) return false;
    g_seats[static_cast<size_t>(seat)].wish = Seat::Wish::TakeBack;
    return true;
}

bool DecideOnce(int seat) {
    if (!Taken(seat) || seat != Deciding() || AlwaysComputer(seat) || g_seats[static_cast<size_t>(seat)].standIn) return false;
    // The match has no frames of its own, see BeforeFrame, while an arcade game runs.
    if (const uint32_t progress = Memory::Read32(kProgress); OnlineMatch::Playing() && InArcade(progress)) SitDown(progress, seat, true);
    else g_seats[static_cast<size_t>(seat)].wish = Seat::Wish::Once;
    return true;
}

bool FinishTurn(int seat) {
    if (!Taken(seat) || AlwaysComputer(seat) || g_seats[static_cast<size_t>(seat)].standIn) return false;
    const uint32_t progress = Memory::Read32(kProgress);
    if (seat != static_cast<int>(Memory::Read32(progress + kCurrent))) return false;
    if (OnlineMatch::Playing() && InArcade(progress)) SitDownForTurn(progress, seat);
    else g_seats[static_cast<size_t>(seat)].wish = Seat::Wish::Turn;
    return true;
}

bool TimeIsUp(int seat) {
    if (seat < 0 || seat >= kSeats) return false;
    const Seat& s = g_seats[static_cast<size_t>(seat)];
    return s.standIn && (s.once || s.forTurn);
}

void ArcadeOpens() {
    for (int i = 0; i < kSeats; ++i)
        if (Taken(i)) PlaysArcade(i);    // all of them choose in the slime race
}

uint32_t Buttons(int controller, bool shared, uint32_t buttons) {
    if (Memory::Read32(kProgress) == 0) return buttons;
    for (int i = 0; i < kSeats; ++i) {
        const Seat& seat = g_seats[static_cast<size_t>(i)];
        if (!seat.presses || (!shared && std::max(0, static_cast<int32_t>(Memory::Read32(Info(i) + kController))) != controller)) continue;
        // Twice in a second: another choice now and then, or OK. None of these games is about speed.
        constexpr uint32_t kRight = 0x0002;
        static uint32_t frame = 0, press = 0;
        static std::minstd_rand chance{std::random_device{}()};
        if (frame++ % 30 == 0) press = chance() % 3 == 0 ? kRight : FsInput::kA;
        return frame % 30 < 4 ? press : 0;
    }
    return buttons;
}

bool Concede(int seat) {
    if (!Taken(seat) || Conceded(seat) || AlwaysComputer(seat)) return false;
    if (OnlineMatch::Playing() && Memory::Read32(Info(seat) + kElsewhere) == 0) {
        OnlineMatch::Concede(seat);
        return HandOver(seat);    // the computer makes that decision
    }
    ConcedeNow(seat);
    return true;
}
void ConcedeNow(int seat) { g_seats[static_cast<size_t>(seat)].wish = Seat::Wish::Concede; }

void CloseShortcut(int number) {
    const uint32_t progress = Memory::Read32(kProgress);
    if (progress == 0 || number != static_cast<int>(Memory::Read32(progress + kCurrent))) return;
    if (const uint32_t panel = Memory::Read32(progress + kPlayerPanel); panel != 0) Memory::Write8(panel + kPanelShortcut, 0);
    if (const uint32_t help = Memory::Read32(progress + kButtonHelp); help != 0) Memory::Write32(help + kPanelButton, ~0u);
}

void GiveAway(int number) {
    const uint32_t progress = Memory::Read32(kProgress), info = Info(number);
    if (Memory::Read32(info + kControl) == kByComputer && Memory::Read32(info + kElsewhere) == 0) return;
    g_seats[static_cast<size_t>(number)].givenAway = true;
    Memory::Write32(info + kControl, kByComputer);
    Memory::Write32(info + kFromTheStart, 1);
    Memory::Write32(info + kElsewhere, 0);
    CloseShortcut(number);
    if (number != static_cast<int>(Memory::Read32(progress + kCurrent)) || !CanCancel(Memory::Read32(progress + kMode))) return;
    // The game only backs out for a person's seat that has a controller here, so it is one until that is done.
    g_backsOut = number;
    g_itsController = Memory::Read32(info + kController);
    Memory::Write32(info + kFromTheStart, 0);
    Memory::Write32(info + kController, 0);
    Memory::Write32(progress + kRelief, kReliefBacksOut);
}
bool BacksOut() { return g_backsOut >= 0; }

void TurnAgain() {
    g_stuck = {};
    FsGameMenu::ForgetMatch();
    const uint32_t progress = Memory::Read32(kProgress);
    // Left as it is, a computer would go on cancelling in a turn that has just begun.
    Memory::Write32(progress + kRelief, 0);
    // The turn has its whole time again.
    for (int i = 0; i < kSeats; ++i)
        if (TimeIsUp(i)) StandUp(progress, i);
    CloseShortcut(static_cast<int>(Memory::Read32(progress + kCurrent)));
    g_finished = false;
    if (g_backsOut < 0) return;
    const uint32_t info = Info(g_backsOut);
    // Either its player has the seat again, or it is a computer's as if it had been from the start.
    Memory::Write32(info + kFromTheStart, Memory::Read32(info + kElsewhere) != 0 ? 0 : 1);
    Memory::Write32(info + kController, g_itsController);
    Memory::Write32(progress + kReliefBack + static_cast<uint32_t>(g_backsOut) * 4, 0);
    g_backsOut = -1;
}

bool ConcededMatch() { return g_finished; }
bool Conceded(int seat) { return seat >= 0 && seat < kSeats && g_seats[static_cast<size_t>(seat)].conceded; }

int Deciding() {
    const uint32_t progress = Memory::Read32(kProgress);
    if (progress == 0) return -1;
    const int seat = Asked(progress);
    return seat < kSeats ? seat : -1;
}

void MatchStarting() {
    Load();
    FsGameMenu::ForgetMatch();
    g_seats = {};
    g_stuck = {};
    g_finished = g_asksToConcede = false;
    g_moreRows = 0;
    g_backsOut = -1;
    for (auto& row : g_lastOffer) row.fill(-1);
    const std::lock_guard lock(g_lock);
    g_rows = {};
    g_clicked = {};
}

void MatchEnding() {
    FsGameMenu::ForgetMatch();
    const std::lock_guard lock(g_lock);
    g_match = false;
}

void DuringArcade() {
    const uint32_t progress = Memory::Read32(kProgress);
    if (progress == 0 || !OnlineMatch::Playing() || !InArcade(progress)) return;
    Share();
    TakeTestWish();
    for (int i = 0; i < kSeats; ++i) {
        Seat& seat = g_seats[static_cast<size_t>(i)];
        if (!Taken(i) || seat.wish != Seat::Wish::HandOver) continue;
        seat.wish = Seat::Wish::None;
        if (!seat.standIn) MatchLog::Event("hand_over", {{"player", i}});
        SitDown(progress, i, false);
    }
}

void BeforeFrame(CpuContext* ctx, uint32_t progress) {
    Share();
    TakeTestWish();
    if (Memory::Read8(progress + kModeIsNew) != 0) ++g_steps;
    ++g_frame;
    if (g_backsOut >= 0) {
        if (Memory::Read32(progress + kRelief) != kReliefBacksOut) {
            const uint32_t info = Info(g_backsOut);
            Memory::Write32(info + kFromTheStart, 1);
            Memory::Write32(info + kController, g_itsController);
            Memory::Write32(progress + kReliefBack + static_cast<uint32_t>(g_backsOut) * 4, 0);
            CloseShortcut(g_backsOut);
            g_backsOut = -1;
        }
    }
    bool conceded = false;
    for (int i = 0; i < kSeats; ++i) {
        if (!Taken(i) || i == g_backsOut) continue;
        Seat& seat = g_seats[static_cast<size_t>(i)];
        const uint32_t info = Info(i);
        if (seat.presses) {
            if (InArcade(progress)) continue;    // what is wished for waits
            seat.presses = false;    // and once it is over, the computer decides by itself again
            Memory::Write32(info + kControl, kByComputer);
        }
        if (seat.standIn && InArcade(progress)) {
            PlaysArcade(i);
            if (seat.presses) continue;
        }
        // "Out for lunch" and its way back are the game's own, so look at what they did.
        const bool computer = Memory::Read32(info + kControl) == kByComputer;
        if (seat.standIn && !computer) {
            seat.standIn = seat.returns = seat.once = seat.forTurn = false;
            MatchLog::Event("take_back", {{"player", i}});
        } else if (!seat.standIn && computer && Memory::Read32(info + kFromTheStart) == 0 && Memory::Read32(info + kElsewhere) == 0) {
            seat.standIn = true;
            seat.once = false;
            for (size_t k = 0; k < kKept.size(); ++k) seat.before[k] = Memory::Read32(info + kKept[k]);
            seat.before[0] = kByPerson;
            MatchLog::Event("hand_over", {{"player", i}});
        }
        const bool elsewhere = Memory::Read32(info + kElsewhere) != 0;
        switch (std::exchange(seat.wish, Seat::Wish::None)) {
        case Seat::Wish::None: break;
        case Seat::Wish::HandOver:
            if (!seat.standIn) MatchLog::Event("hand_over", {{"player", i}});
            SitDown(progress, i, false);
            if (i == static_cast<int>(Memory::Read32(progress + kCurrent))) ShowSign(ctx, progress);
            break;
        case Seat::Wish::TakeBack: seat.returns = seat.standIn; break;
        case Seat::Wish::Once:
            if (Asked(progress) == i) SitDown(progress, i, true);
            break;
        case Seat::Wish::Turn:
            if (static_cast<int>(Memory::Read32(progress + kCurrent)) == i && !seat.standIn) SitDownForTurn(progress, i);
            break;
        case Seat::Wish::Concede:
            MatchLog::Event("concede", {{"player", i}});
            seat.conceded = true;
            seat.concededTurn = std::max(1u, Memory::Read32(PlayerAddress(i) + kTurns));
            // Played on another machine, it is that machine's computer that plays on.
            if (!elsewhere) SitDown(progress, i, false);
            break;
        }
        if (seat.conceded) {
            seat.returns = seat.once = seat.forTurn = false;
            Memory::Write8(PlayerAddress(i) + kGoal, 0);
            conceded = true;
        }
        if (seat.forTurn) {
            // Without this, a button would bring the player back at the turn menu, as from "Out for lunch".
            Memory::Write32(progress + kReliefBack + static_cast<uint32_t>(i) * 4, 0);
            const bool another = static_cast<int>(Memory::Read32(progress + kCurrent)) != i || Memory::Read32(PlayerAddress(i) + kTurns) != seat.turn;
            if (Memory::Read32(progress + kMode) == kTurnBegins && another) StandUp(progress, i);
            continue;
        }
        if (seat.once && OnceDone(progress, seat)) seat.returns = true;
        if (seat.once && seat.returns) {
            // The decision is made, and what comes now has not begun. So this one can change hands anywhere.
            if (!Shared(Memory::Read32(progress + kMode))) StandUp(progress, i);
        } else if (seat.returns && CanStandUp(progress, i)) {
            StandUp(progress, i);
        }
    }
    if (conceded && !g_finished && NobodyLeftToPlay()) Finish(ctx, progress);
}

bool ComputersWait() {
    Load();
    return g_turnsBetweenOffers > 0;
}
void SetComputersWait(bool wait) {
    g_turnsBetweenOffers = wait ? kWaits : 0;
    RuntimeConfigFile::WriteSetting(kSection, "turns_between_offers", std::to_string(g_turnsBetweenOffers));
}

void DrawWindow() {
    static int asking = -1;
    const std::lock_guard lock(g_lock);
    if (!g_match) {
        asking = -1;
        ImGui::TextUnformatted("During a match, you can leave your seat to the computer here, take it back, or concede.");
    } else {
        for (int i = 0; i < kSeats; ++i) {
            const auto n = static_cast<size_t>(i);
            const Row& row = g_rows[n];
            if (!row.present) continue;
            ImGui::PushID(i);
            const char* state = "";
            switch (row.plays) {
            case Plays::Nobody: break;
            case Plays::Person: state = "a player"; break;
            case Plays::Computer: state = "a computer player"; break;
            case Plays::StandIn: state = "the computer, for now"; break;
            case Plays::Conceded: state = "conceded; the computer plays on"; break;
            case Plays::Elsewhere: state = "a player elsewhere"; break;
            }
            ImGui::Text("%s: %s%s", row.name.c_str(), state, row.changing ? " (changing as soon as possible)" : "");
            if (row.plays == Plays::Person || row.plays == Plays::StandIn) {
                if (asking == i) {
                    ImGui::TextUnformatted("Give up this match? The computer plays on, and this player comes last.");
                    if (ImGui::Button("Concede")) {
                        g_clicked[n] = Seat::Wish::Concede;
                        asking = -1;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel")) asking = -1;
                } else {
                    if (row.plays == Plays::Person ? ImGui::Button("Let the computer play") : ImGui::Button("Take the seat back"))
                        g_clicked[n] = row.plays == Plays::Person ? Seat::Wish::HandOver : Seat::Wish::TakeBack;
                    ImGui::SameLine();
                    if (ImGui::Button("Concede...")) asking = i;
                }
            }
            ImGui::Spacing();
            ImGui::PopID();
        }
    }
    ImGui::Separator();
    int limit = FsTrades::Limit();
    ImGui::BeginDisabled(FsTrades::IsSetForMatch());    // the host or a preset decides
    if (ImGui::SliderInt("Trade offers to the same player per turn", &limit, 0, FsTrades::kMost, limit == 0 ? "No limit" : "%d")) FsTrades::Set(limit);
    ImGui::EndDisabled();
    bool wait = ComputersWait();
    if (ImGui::Checkbox("Computer players wait 5 turns before they offer the same player another trade", &wait)) SetComputersWait(wait);
}

// Game::GameProgress::IsCanReliefBackReq(): may the player take the seat back by holding the button? Not when it was
// given up, or was never theirs.
extern "C" void FS_SeatMayComeBack(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C24C8u);
    const int seat = static_cast<int>(Memory::Read32(ctx->gpr[3] + kCurrent));
    (*next)(ctx);
    if (seat < 0 || seat >= kSeats) return;
    const Seat& s = g_seats[static_cast<size_t>(seat)];
    if (s.conceded || (s.standIn && (s.once || s.before[2] != 0))) ctx->gpr[3] = 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C24C8, FS_SeatMayComeBack, "FS_SeatMayComeBack");

// Game::GameInputBase::SetAiCommand(command, answer): a venture card asks the computer once, as it is drawn, what it would do
// with it, such as which shop it picks. The answer goes to whoever plays the seat, and a person's input drops it. So a
// computer that sat down after that would never pick one. Everything else is told to the computer in any case.
extern "C" void FS_PlanForStandIn(CpuContext* ctx) {
    const uint32_t progress = Memory::Read32(kProgress), command = ctx->gpr[4], answer = ctx->gpr[5];
    if (progress == 0) return;
    constexpr uint32_t kComputers = 0x2B4;    // the inputs of Game::GameInputCpu, by seat
    const uint32_t computer = Memory::Read32(progress + kComputers + Memory::Read32(progress + kCurrent) * 4);
    if (computer == 0 || computer == ctx->gpr[3]) return;
    Call(ctx, 0x800AE44Cu, {computer, command, answer});
}
REGISTER_NATIVE_WRAPPER_AS(0xF00985FC, FS_PlanForStandIn, "FS_PlanForStandIn");

// Game::GameInputCpu::getInputProc(step, decision, screen): what the computer does now. A player may have begun something
// that the computer never would, such as buying a shop for four times its value, and then it has no plan for the rest:
// it is asked for a shop again and again and names none. So a stand-in that gets nowhere goes back, as with "Out for
// lunch", and decides by itself from there. Where the game doesn't let it, it takes the first thing that the game accepts.
// These are decisions like any other, so an online match stays in step.
extern "C" void FS_StandInIsAsked(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800AE674u);
    const uint32_t input = ctx->gpr[3], mode = ctx->gpr[4], decision = ctx->gpr[5], progress = Memory::Read32(kProgress);
    (*next)(ctx);
    const uint32_t number = Memory::Read32(input + 0x30);
    if (progress == 0 || number >= kSeats || mode != Memory::Read32(progress + kMode) || mode >= 256) return;
    const Seat& seat = g_seats[number];
    // In an auction the computer may well have nothing to say.
    if (!(seat.standIn || seat.givenAway) || Between(mode, kAuctionFirst, kAuctionLast) || Between(mode, kArcadeFirst, kArcadeLast)) return;

    // FS_TEST_NO_PLAN=1: it has no answer to anything, so this has to play whole turns.
    static const bool noPlan = std::getenv("FS_TEST_NO_PLAN") != nullptr;
    const bool tests = noPlan && (!OnlineMatch::Playing() || FsOnline::OnTestServer());
    if (tests) ctx->gpr[3] = 0;

    constexpr uint32_t kStepsLeft = 0x41C, kWaitsForPeople = 0x84, kCardPick = 0x30, kCardAsks = 0x27, kCardWentBack = 0x29, kWalks = 8;
    // "Give up on buying the shop?" Its plan for this step is for the question before, if there was one.
    if (mode != kCardPick && mode != kCardAsks && mode != kCardWentBack) g_stuck.gaveUp = false;
    if (g_stuck.gaveUp && mode == kCardAsks && ctx->gpr[3] != 0) Memory::Write32(decision + 0x10, 0);    // Yes
    const std::array<uint32_t, 5> at = {number, Memory::Read32(PlayerAddress(static_cast<int>(number)) + kTurns), mode, Memory::Read32(progress + kStepsLeft), g_steps};
    static auto then = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::min(std::chrono::duration<double>(now - std::exchange(then, now)).count(), 0.1);    // a computer that stands still gets longer
    if (at != g_stuck.at) {
        if (at[0] != g_stuck.at[0] || at[1] != g_stuck.at[1]) g_stuck.backs = {};
        g_stuck.at = at;
        g_stuck.seconds = 0;
        g_stuck.presses = 0;
        g_stuck.pressedIn = g_frame - 1;
        return;
    }
    const auto answer = [&] {
        {
            const FsGuest::Stack stack(ctx);
            Call(ctx, 0x80266E58u, {decision});    // ST_PROGRESS_STREAM_DATA::Init
        }
        Memory::Write16(decision, static_cast<uint16_t>(mode));
        Memory::Write8(decision + 4, g_stuck.act);
        Memory::Write8(decision + 5, static_cast<uint8_t>(number));
        Memory::Write32(decision + 0x10, g_stuck.value);
        ctx->gpr[3] = 1;
    };
    if (g_stuck.presses > 0 && g_stuck.pressedIn == g_frame) return answer();
    g_stuck.seconds += passed;
    // Where a place on the board is picked: to buy, invest or sell, for a venture card, or for a trade.
    constexpr std::array<uint32_t, 11> kPicksPlace = {0x10, 0x30, 0x40, 0x47, 0x4B, 0x6A, 0x79, 0x8A, 0x9A, 0xA5, 0xB0};
    constexpr int kBacks = 3;    // presses
    const bool place = std::find(kPicksPlace.begin(), kPicksPlace.end(), mode) != kPicksPlace.end();
    // Without any answer, or with a place that there isn't, it won't get better. Otherwise the screen may just be slow.
    // All of it is shorter than the host waits for a guest (OnlineTimer's kPatience).
    const bool answers = ctx->gpr[3] != 0;
    const bool nowhere = place && answers && Memory::Read32(input + 0xF8) >= Memory::Read32(FsGuest::kPlaceNum);
    const double wait = tests || nowhere ? 1 : mode == kWaitsForPeople ? 12 : answers && !place ? 10 : 5;
    const int press = g_stuck.presses;
    const int tries = mode == kWalks ? press : press - kBacks;    // on foot, going back would undo its own steps
    if (g_stuck.seconds < wait + std::min(press, kBacks) * 0.5 + std::max(0, tries) * (place ? 0.1 : 0.5)) return;
    ++g_stuck.presses;
    if (press == 0) {
        RT_LOG(RT_TAG_RUNTIME) << "Seats: the computer gets nowhere for seat " << number << " in step " << mode << std::endl;
        ++g_stuck.backs[mode];
    }
    // Buttons, as the game's own stand-in presses them: what was pressed, what is held and what repeats.
    constexpr uint32_t kBack = 0x02008020, kOk = 0x01004010;
    constexpr std::array<uint32_t, 4> kWays = {0x00100401, 0x00200802, 0x00401004, 0x00802008};
    static std::minstd_rand random{std::random_device{}()};    // only the copy that decides gets here
    const std::vector<int32_t> ways = mode == kWalks ? OnlineMoves::Ways(ctx) : std::vector<int32_t>{};
    uint8_t& act = g_stuck.act = 0;
    uint32_t& value = g_stuck.value = kOk;
    if (tries < 0) {
        if (g_stuck.backs[mode] > 2 || mode == kTurnMenu) return;    // it comes back here every time, or there is no way back
        value = kBack;
        g_stuck.gaveUp = mode == kCardPick;
    } else if (place && tries % 8 != 7) {
        act = 1;    // picked
        value = static_cast<uint32_t>(tries - tries / 8) % std::max(1u, Memory::Read32(FsGuest::kPlaceNum));
    } else if (!ways.empty()) {
        act = 1;
        value = static_cast<uint32_t>(ways[random() % ways.size()]);
    } else if (!place && tries % 2 == 1) {
        value = kWays[random() % kWays.size()];
    }
    g_stuck.pressedIn = g_frame;
    answer();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00AE674, FS_StandInIsAsked, "FS_StandInIsAsked");

// Game::ReliefUI::exec(): the "Out for lunch" sign, with how to come back. Who conceded does not, so it is left out.
extern "C" void FS_LunchSign(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80232B44u);
    const uint32_t sign = ctx->gpr[3], opened = Memory::Read32(sign + kSignOpened), progress = Memory::Read32(kProgress);
    const bool hide = g_finished || (progress != 0 && Conceded(static_cast<int>(Memory::Read32(progress + kCurrent))));
    if (hide) Memory::Write32(sign + kSignOpened, 0);
    (*next)(ctx);
    if (hide) Memory::Write32(sign + kSignOpened, opened);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0232B44, FS_LunchSign, "FS_LunchSign");

// Gm::Board::CalcRanking(kind): 1 is the order at the end of the match. Who gave up counts as bankrupt in that turn.
extern "C" void FS_RankConceded(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80083210u);
    const bool changes = ctx->gpr[4] == 1 && ctx->gpr[3] == FsMods::kBoard;
    std::array<uint32_t, kSeats> bankrupt{};
    for (int i = 0; changes && i < kSeats; ++i) {
        const uint32_t player = PlayerAddress(i);
        bankrupt[static_cast<size_t>(i)] = Memory::Read32(player + kBankruptTurn);
        if (!Conceded(i) || static_cast<int32_t>(bankrupt[static_cast<size_t>(i)]) > 0) continue;
        Memory::Write32(player + kBankruptTurn, g_seats[static_cast<size_t>(i)].concededTurn);
        Memory::Write8(player + kGoal, 0);
    }
    (*next)(ctx);
    for (int i = 0; changes && i < kSeats; ++i) Memory::Write32(PlayerAddress(i) + kBankruptTurn, bankrupt[static_cast<size_t>(i)]);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0083210, FS_RankConceded, "FS_RankConceded");

// Ai::Player::AskMainMenu(Command&): what the computer does before it rolls, one thing at a time, and 0 to roll.
extern "C" void FS_CpuMainMenu(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800A5284u);
    const uint32_t ai = ctx->gpr[3], command = ctx->gpr[4];
    Load();
    for (;;) {
        (*next)(ctx);
        if (Memory::Read32(command) != kOffersTrade || MayOffer(ai, command)) return;
        ctx->gpr[3] = ai;
        ctx->gpr[4] = command;
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF00A5284, FS_CpuMainMenu, "FS_CpuMainMenu");

// ---- "Concede" in the turn menu, under Other ----

namespace {
constexpr int32_t kConcedeRow = 0x100;    // what choosing it answers; the game's own are 0 to 6
}

// Game::MenuWindowUI::Open(mode, rows and look, title, text, size)
extern "C" void FS_OpenMenuWindow(CpuContext* ctx) {
    static const auto game = ::GuestFunctions::NextTranslation(0x801EC2BCu);
    const auto next = [](CpuContext* now) {
        FsParty::MenuOpens(now);
        (*game)(now);
    };
    if (g_moreRows > 0) {
        ctx->gpr[5] += g_moreRows;
        return next(ctx);
    }
    const uint32_t progress = Memory::Read32(kProgress);
    const bool concede = g_asksToConcede && progress != 0 && Memory::Read32(progress + kMode) == kReliefMenu;
    const bool refuse = FsTrades::OnlyRow(ctx->gpr[5]);
    if (!concede && !refuse) return next(ctx);
    const FsGuest::Stack stack(ctx, 16);
    const std::array<uint32_t, 6> arguments = {ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], stack.at(0), ctx->gpr[8]};
    FsGuest::MakeString(ctx, stack.at(0), refuse ? FsTrades::Refusal() : Text().question);
    for (uint32_t i = 0; i < arguments.size(); ++i) ctx->gpr[3 + i] = arguments[i];
    next(ctx);
    FsGuest::DropString(ctx, stack.at(0));
}
REGISTER_NATIVE_WRAPPER_AS(0xF01EC2BC, FS_OpenMenuWindow, "FS_OpenMenuWindow");

// Game::GPProcOtherMenu::procOpenMenu(). "Quick save" for matches with friends (fs_saved_matches.cpp) and "Concede" go
// into the same menu.
extern "C" void FS_FillOtherMenu(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801D198Cu);
    const uint32_t self = ctx->gpr[3], progress = Memory::Read32(self + 0x18);
    g_asksToConcede = false;
    const bool add = Memory::Read8(FsGuest::kBoard + 0x573D) == 0;    // not in the lesson
    const bool ours = add && FsGameMenu::OpensInMatch(progress);
    g_moreRows = (SavedMatches::OtherMenuOpens(ctx) ? 1 : 0) + (add ? 1 : 0) + (ours ? 1 : 0);
    ctx->gpr[3] = self;
    (*next)(ctx);
    g_moreRows = 0;
    SavedMatches::OtherMenuIsOpen();
    if (!add) return;
    const uint32_t menu = Memory::Read32(progress + kMenu), rows = Memory::Read32(menu + 0x178);
    const FsGuest::Stack stack(ctx, 16);
    FsGuest::MakeString(ctx, stack.at(0), Text().concede);
    Call(ctx, 0x801ECA90, {menu, rows - 1, static_cast<uint32_t>(kConcedeRow), stack.at(0), 1});    // SetSelector
    FsGuest::DropString(ctx, stack.at(0));
    if (!ours) return;
    FsGuest::MakeString(ctx, stack.at(0), "Suit Yourself");
    Call(ctx, 0x801ECA90, {menu, rows - 2, static_cast<uint32_t>(FsGameMenu::kMatchRow), stack.at(0), 1});
    FsGuest::DropString(ctx, stack.at(0));
}
REGISTER_NATIVE_WRAPPER_AS(0xF01D198C, FS_FillOtherMenu, "FS_FillOtherMenu");

// Game::GPProcOtherMenu::Proc(GameProgress*, GameInputBase*). "Concede" asks first, with the question of "Out for lunch".
extern "C" void FS_OtherMenu(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801D203Cu);
    if (FsGameMenu::RunInMatch(ctx, ctx->gpr[3])) return;
    const uint32_t progress = Memory::Read32(ctx->gpr[3] + 0x18), menu = Memory::Read32(progress + kMenu);
    (*next)(ctx);
    if (Memory::Read32(progress + kMode) != 0x5F || static_cast<int32_t>(Memory::Read32(menu + 0x164)) < 4) return;
    const auto row = static_cast<int32_t>(Memory::Read32(menu + 0x168));
    if (row < 0 || static_cast<int32_t>(Memory::Read32(menu + 0x124 + static_cast<uint32_t>(row) * 4)) != kConcedeRow) return;
    g_asksToConcede = true;
    const FsGuest::Stack stack(ctx);
    Call(ctx, 0x800C08E8, {progress, kReliefMenu, ~0u, ~0u, 0});
}
REGISTER_NATIVE_WRAPPER_AS(0xF01D203C, FS_OtherMenu, "FS_OtherMenu");

// Game::GameProgress::ChangeRelief(): the answer to that question was yes.
extern "C" void FS_LeaveSeat(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C2224u);
    const int seat = static_cast<int>(Memory::Read32(ctx->gpr[3] + kCurrent));
    (*next)(ctx);
    if (std::exchange(g_asksToConcede, false)) Concede(seat);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C2224, FS_LeaveSeat, "FS_LeaveSeat");

} // namespace FsSeats
