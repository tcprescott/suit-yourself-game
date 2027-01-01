// The test menu. A command becomes a wish, and each frame looks whether the wish can be granted now:
//
//   in the menus   a match starts through fs_test_play.cpp, which skips the screens that choose one
//   in a match     another match has to wait until this one is left. Everything else happens in a person's turn menu,
//                  where nothing is half done, by sending the match to one of the game's own steps
//                  (GameProgress::changeMode).
//
// A saved moment is a match setup, the players and the match's state (fs_match_state.h). To go back to it, a match is
// started by the setup, and the state is put on the board as soon as the first turn begins.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_jump.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <toml.hpp>

#include "custom_boards.h"
#include "fs_event_squares.h"
#include "fs_guest.h"
#include "fs_match_entry.h"
#include "fs_match_log.h"
#include "fs_match_setup.h"
#include "fs_match_state.h"
#include "fs_mod_cards.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_test_cpu.h"
#include "fs_test_play.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace fs = std::filesystem;

namespace FsJump {
namespace {
using FsGuest::Call;
using matchsetup::Setup;

constexpr int kSeats = 4, kCharacters = 26, kCards = 128, kMostRoll = 8, kMostCash = 999999;

// Game::GameProgress
constexpr uint32_t kProgress = 0x80817708u, kManager = 0x28, kMode = 0x38, kModeIsNew = 0x70, kRelief = 0x1BC, kWalk = 0x210;
constexpr uint32_t kTiles = 0x284, kPieces = 0x288, kMenu = 0x314, kCurrent = 0x408, kWinner = 0x410, kStatus = 0x348;
constexpr uint32_t kStopKind = 0x22818, kStopAnyway = 2;    // without asking "Stop here?", as some venture cards do
constexpr uint32_t kPrizeRoll = 0x22814;
constexpr uint32_t kWalkStep = 0x28, kWalkTile = 0x88;    // in Game::GPProcWalk: what it is doing, where the player stands
constexpr uint32_t kTurnBegins = 3, kTurnMenu = 4, kWalking = 8, kStop = 9, kCardStep = 0x1F, kVictory = 0x75, kArcade = 0x7B, kArcadeEnds = 0x7D,
                   kTurnEnds = 0x7E, kMatchOver = 0xB5;
constexpr uint32_t kExitMode = 0x4A4, kToResults = 2, kToMainMenu = 3, kToTitle = 4;    // in Game::GameManager
constexpr uint32_t kScenes = 0x80817DC4u, kScene = 0x2A8, kOpening = 2;    // Game::GameSequenceManager
constexpr uint32_t kButtonA = 0x800, kButton2 = 0x100;
constexpr uint32_t kOnline = 0x80817EC4u;                // Game::GameSequenceDataAdapter
// The match settings (Game::GAMESELECT_INFO), and in each of their four players.
constexpr uint32_t kMap = 0x214, kTarget = 0x218, kEasy = 0x226, kNoComputerTrades = 0x227, kBankruptcies = 0x229, kOnlyBlocks = 0x22A,
                   kVacantPlots = 0x22C, kArcadeKind = 0x238, kEasyMaps = 21;
constexpr uint32_t kInfo = 4, kInfoSize = 0x84, kCharacter = 0x40, kComputer = 0x54, kComputerHere = 0x58, kElsewhere = 0x5C, kPort = 0x60, kColor = 0x6C;
// Gm::Board and its players
constexpr uint32_t kBoardTarget = FsGuest::kBoard + 0x540C, kLastRoll = FsGuest::kBoard + 0x5734, kOwner = 0x20, kCash = 0x408, kSquare = 0x40C, kActive = 0x470, kGoal = 0x471;

constexpr std::array<const char*, 4> kArcadeGames{"round-the-blocks", "memory-block", "dart-of-gold", "slurpodrome"};
constexpr std::array<const char*, 4> kArcadeLabels{"Round the Blocks", "Memory Block", "Dart of Gold", "Slurpodrome"};

constexpr uint8_t kBank = 0x01;
// Kinds of squares by name. Those that need nothing of the board can be lent to a square that is something else.
struct Kind {
    const char* name;
    uint8_t type;
    bool lend;
};
constexpr std::array<Kind, 22> kKinds{{{"shop", 0x00, false}, {"owned-shop", 0x00, false}, {"bank", kBank, true}, {"venture", 0x02, true},
    {"spade", 0x03, true}, {"heart", 0x04, true}, {"diamond", 0x05, true}, {"club", 0x06, true}, {"change-of-suit", 0x07, true},
    {"take-a-break", 0x0B, true}, {"boon", 0x0C, true}, {"boom", 0x0D, true}, {"stockbroker", 0x0E, true}, {"roll-on", 0x10, true},
    {"arcade", 0x11, true}, {"switch", 0x12, false}, {"cannon", 0x13, false}, {"lift", 0x20, false}, {"magmalice", 0x21, false},
    {"event", 0x2E, false}, {"vacant-plot", 0x30, false}, {"doorway", 0x1C, false}}};

struct Match {
    Setup setup;
    FsTestPlay::Players players;
    bool mods = true;
    bool watch = false;    // only computer players
};
struct Wish {
    std::string command;
    std::optional<Match> match;      // leave for this one first
    std::vector<uint8_t> state;      // of a saved moment, to put on its board
    bool toTitle = false;
    // In a person's turn. Gives why it can't be done, or nothing.
    std::function<std::string(CpuContext*, uint32_t)> act;
    bool left = false, started = false, arrived = false;    // out of the old match, on the way to the new one, in it
};
std::optional<Wish> g_wish;
Status g_status;
std::optional<Match> g_last;    // the match that a jump within a match starts when none is being played
int g_roll = 0;                 // the next roll, or 0
struct Lent {
    uint32_t place;
    uint16_t loaded;
    uint8_t type;
    bool used;
};
std::optional<Lent> g_lent;    // a square that is another kind for this turn

void Finish(Status::State state, std::string text = {}) {
    if (g_wish) RT_LOG(RT_TAG_RUNTIME) << "Test menu: " << g_wish->command << (state == Status::State::Done ? "" : ": " + text) << std::endl;
    g_wish.reset();
    g_status = {state, std::move(text)};
}
void Wait(const char* text) {
    if (g_status.text != text) g_status = {Status::State::Waiting, text};
}

// ---- words ----

std::string Trim(const std::string& text) {
    const size_t from = text.find_first_not_of(" \t\r\n");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r\n") - from + 1);
}
std::string Lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
std::vector<std::string> Split(const std::string& text, char at) {
    std::vector<std::string> parts;
    size_t from = 0;
    for (size_t to; (to = text.find(at, from)) != std::string::npos; from = to + 1) parts.push_back(Trim(text.substr(from, to - from)));
    parts.push_back(Trim(text.substr(from)));
    return parts;
}
std::optional<int> Number(const std::string& text, int least, int most) {
    if (text.empty() || text.size() > 9 || text.find_first_not_of("0123456789") != std::string::npos) return {};
    const int value = std::atoi(text.c_str());
    return value < least || value > most ? std::nullopt : std::optional(value);
}
template <size_t N>
std::optional<int> Place(const std::array<const char*, N>& names, const std::string& name) {
    const auto it = std::find(names.begin(), names.end(), name);
    return it == names.end() ? std::nullopt : std::optional(static_cast<int>(it - names.begin()));
}

// ---- matches ----

std::string NameOf(const CustomBoards::Listed& board) { return boardfile::textFor(board.settings.name, "en"); }

int UsualTarget(const Setup& setup) {
    if (!setup.customBoard) return FsMatchSetup::UsualTarget(setup.rules, setup.board);
    const auto board = boardfile::readSettings(setup.customBoard->settings);
    return board.settings ? board.settings->targetAmount : 10000;
}

// Reads "BOARD, NAME=VALUE, ...", and gives what is wrong with it, or nothing.
std::string ReadMatch(const std::string& text, Match& match) {
    const std::vector<std::string> parts = Split(text, ',');
    auto rules = matchsetup::Rules::Standard;
    std::optional<int> target, cash, speed;
    int people = 1;
    std::vector<int> characters;
    Setup other;    // for the settings that don't depend on the board
    bool rulesGiven = false;
    for (size_t i = 1; i < parts.size(); ++i) {
        const size_t equals = parts[i].find('=');
        const std::string key = Lower(Trim(parts[i].substr(0, equals)));
        const std::string value = equals == std::string::npos ? "" : Lower(Trim(parts[i].substr(equals + 1)));
        bool good = true;
        if (key == "rules") {
            good = value == "standard" || value == "easy";
            rules = value == "easy" ? matchsetup::Rules::Easy : matchsetup::Rules::Standard;
            rulesGiven = true;
        } else if (key == "target") {
            good = (target = Number(value, 100, 999900)).has_value();
        } else if (key == "cash") {
            good = (cash = Number(value, 0, kMostCash)).has_value();
        } else if (key == "people") {
            const auto number = Number(value, 0, kSeats);
            good = number.has_value();
            people = number.value_or(1);
        } else if (key == "characters") {
            for (const std::string& name : Split(value, '/')) {
                const int character = FsMods::CharacterNumber(name);
                good = good && character >= 0 && character < kCharacters && std::find(characters.begin(), characters.end(), character) == characters.end();
                characters.push_back(character);
            }
            good = good && characters.size() <= kSeats;
        } else if (key == "vacant") {
            const auto place = Place(std::array<const char*, 4>{"none", "some", "half", "all"}, value);
            good = place.has_value();
            other.vacantPlots = static_cast<matchsetup::VacantPlots>(place.value_or(0));
        } else if (key == "bankruptcies") {
            const auto number = Number(value, 1, 3);
            good = number.has_value();
            other.bankruptcies = number.value_or(1);
        } else if (key == "speed") {
            const auto number = Number(value, 1, 3);
            good = number.has_value();
            speed = number;
        } else if (key == "mods") {
            good = value == "on" || value == "off";
            match.mods = value != "off";
        } else {
            return "\"" + key + "\" is no setting of a match.";
        }
        if (!good) return "\"" + value + "\" can't be used for " + key + ".";
    }

    const std::string wanted = Lower(parts[0]);
    const auto& names = matchsetup::boardNames();
    std::optional<int> board = Number(wanted, 1, static_cast<int>(names.size()));
    if (board) --*board;
    for (size_t i = 0; !board && i < names.size(); ++i)
        if (Lower(names[i]) == wanted) board = static_cast<int>(i);
    if (board) {
        match.setup = FsMatchSetup::Fresh(rules, *board);
    } else {
        std::string found;
        for (auto& listed : CustomBoards::List()) {
            if (Lower(NameOf(listed)) != wanted) continue;
            const auto own = listed.settings.rules == boardfile::RuleSet::Easy ? matchsetup::Rules::Easy : matchsetup::Rules::Standard;
            if (rulesGiven && own != rules) {
                found = "That board is for the other rules.";
                continue;
            }
            match.setup = FsMatchSetup::Fresh(own, 0);
            match.setup.customBoard = FsMatchSetup::Whole(std::move(listed.settings), listed.layouts);
            match.setup.target = UsualTarget(match.setup);
            board = 0;
            break;
        }
        if (!board) return found.empty() ? "There is no board \"" + parts[0] + "\"." : found;
    }
    match.setup.name = "Test menu";
    match.setup.turnOrder = matchsetup::TurnOrder::AsPicked;    // so player 1 begins
    match.setup.target = target.value_or(match.setup.target);
    match.setup.cash = cash;
    match.setup.speed = speed.value_or(match.setup.speed);
    match.setup.vacantPlots = other.vacantPlots;
    match.setup.bankruptcies = other.bankruptcies;
    for (int next = 0; characters.size() < kSeats; ++next)
        if (std::find(characters.begin(), characters.end(), next) == characters.end()) characters.push_back(next);
    for (size_t i = 0; i < match.players.size(); ++i)
        match.players[i] = {true, static_cast<int>(i) < std::max(people, 1), static_cast<uint8_t>(characters[i]), static_cast<uint8_t>(i)};
    match.watch = people == 0;
    return matchsetup::check(match.setup);
}

std::string Leave(Match match) {
    if (match.mods) {
        match.setup.mods.clear();
        for (const auto& script : FsMods::Scripts()) match.setup.mods.push_back({script.name, script.source});
    }
    return FsTestPlay::Start(match.setup, match.players);
}

uint32_t InfoOf(int seat) { return FsMatchEntry::Settings() + kInfo + static_cast<uint32_t>(seat) * kInfoSize; }
uint32_t PlayerOf(int seat) { return FsGuest::kPlayers + static_cast<uint32_t>(seat) * FsGuest::kPlayerSize; }

constexpr const char* kNotOnline = "The test menu is off in online matches and their rooms.";

// A match with somebody on another computer, or a room where one can start. Jumping there would leave the computers
// out of step, and be cheating.
bool Online() {
    if (OnlineMatch::Playing() || OnlineRoom::Where() != OnlineRoom::State::None) return true;
    if (Memory::Read32(kProgress) == 0 || FsMatchEntry::Settings() == 0) return false;
    for (int i = 0; i < kSeats; ++i)
        if (Memory::Read32(InfoOf(i) + kElsewhere) != 0) return true;
    return Memory::Read8(kOnline) != 0;
}

// The match being played, so that it can be started again. The seats are in the order of play by now.
std::string ThisMatch(Match& match) {
    const uint32_t at = FsMatchEntry::Settings();
    Setup& setup = match.setup;
    setup = FsMatchSetup::Fresh(Memory::Read8(at + kEasy) != 0 ? matchsetup::Rules::Easy : matchsetup::Rules::Standard, 0);
    setup.name = "Test menu";
    setup.turnOrder = matchsetup::TurnOrder::AsPicked;
    if (const auto* own = CustomBoards::Current()) {
        setup.customBoard = FsMatchSetup::Whole(own->settings, own->layouts);
    } else {
        const uint32_t board = Memory::Read32(at + kMap) - (setup.rules == matchsetup::Rules::Easy ? kEasyMaps : 0);
        if (board >= matchsetup::boardNames().size()) return "Moments of this match can't be saved.";
        setup.board = static_cast<int>(board);
    }
    setup.target = std::clamp(static_cast<int>(Memory::Read32(at + kTarget)), 100, 999900);
    setup.computerTrades = Memory::Read8(at + kNoComputerTrades) == 0;
    setup.bankruptcies = std::clamp<int>(Memory::Read8(at + kBankruptcies), 1, 3);
    setup.arcade = Memory::Read8(at + kOnlyBlocks) != 0 ? matchsetup::Arcade::RoundTheBlocks : matchsetup::Arcade::All;
    setup.vacantPlots = static_cast<matchsetup::VacantPlots>(std::min<int>(Memory::Read8(at + kVacantPlots), 3));
    std::array<bool, kCharacters> taken{};
    for (int i = 0; i < kSeats; ++i) {
        const uint32_t info = InfoOf(i);
        auto& seat = match.players[static_cast<size_t>(i)];
        // Somebody who is out for lunch, or whom the computer plays in a test, is still a person.
        seat = {Memory::Read8(info) != 0, Memory::Read32(info + kComputerHere) == 0, Memory::Read8(info + kCharacter),
                static_cast<uint8_t>(std::min(Memory::Read32(info + kColor), 15u))};
        // A Mii stays behind: some character takes its place.
        if (seat.character >= kCharacters || taken[seat.character]) seat.character = 0xFF;
        else if (seat.used) taken[seat.character] = true;
    }
    for (auto& seat : match.players)
        if (seat.character == 0xFF)
            for (uint8_t next = 0; seat.character == 0xFF && next < kCharacters; ++next)
                if (!std::exchange(taken[next], true)) seat.character = next;
    return matchsetup::check(setup);
}

// ---- moments ----
//
// A text line with the players, the size of the setup, the setup as text, then the state to the end.

constexpr const char* kMomentStart = "Suit Yourself moment 1";

fs::path Moments() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "test-moments"; }
fs::path MomentPath(const std::string& name) { return Moments() / RuntimeConfigFile::PathFromUtf8(name + ".moment"); }

std::vector<std::string> MomentNames() {
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(Moments(), error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".moment") names.push_back(RuntimeConfigFile::PathToUtf8(it->path().stem()));
    std::sort(names.begin(), names.end());
    return names;
}

std::string SaveMoment(CpuContext* ctx, const std::string& name) {
    Match match;
    if (std::string problem = ThisMatch(match); !problem.empty()) return problem;
    const std::vector<uint8_t> state = MatchState::Take(ctx);
    if (state.empty()) return "The match could not be read.";
    const std::string setup = matchsetup::write(match.setup);
    std::string out = kMomentStart;
    for (const auto& seat : match.players)
        out += " " + std::to_string(seat.used) + " " + std::to_string(seat.person) + " " + std::to_string(seat.character) + " " + std::to_string(seat.color);
    out += " " + std::to_string(setup.size()) + "\n" + setup;
    out.append(reinterpret_cast<const char*>(state.data()), state.size());
    std::error_code error;
    fs::create_directories(Moments(), error);
    // Next to it first, so that a full disk doesn't cost the old one.
    fs::path part = MomentPath(name);
    part += ".part";
    {
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        file.write(out.data(), static_cast<std::streamsize>(out.size()));
        file.close();
        if (!file) return "The moment could not be saved. Is the disk full?";
    }
    fs::rename(part, MomentPath(name), error);
    return error ? "The moment could not be saved." : "";
}

// The file may come from somebody else, so everything in it is checked: here, and once its board is there.
std::string ReadMoment(const std::string& name, Match& match, std::vector<uint8_t>& state) {
    const fs::path path = MomentPath(name);
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error) return "There is no moment \"" + name + "\".";
    if (size > matchsetup::kMostBytes + MatchState::kMostBytes + 1000) return "That is no saved moment.";
    std::ifstream file(path, std::ios::binary);
    const std::string in{std::istreambuf_iterator<char>(file), {}};
    const size_t line = in.find('\n'), start = std::strlen(kMomentStart);
    if (line == std::string::npos || line > 200 || in.compare(0, start, kMomentStart) != 0) return "That is no saved moment, or one of another version.";
    const std::vector<std::string> numbers = Split(Trim(in.substr(start, line - start)), ' ');
    if (numbers.size() != kSeats * 4 + 1) return "The moment is damaged.";
    std::array<bool, kCharacters> taken{};
    for (size_t i = 0; i < kSeats; ++i) {
        const auto used = Number(numbers[i * 4], 0, 1), person = Number(numbers[i * 4 + 1], 0, 1);
        const auto character = Number(numbers[i * 4 + 2], 0, kCharacters - 1), color = Number(numbers[i * 4 + 3], 0, 15);
        if (!used || !person || !character || !color || std::exchange(taken[static_cast<size_t>(*character)], true)) return "The moment is damaged.";
        match.players[i] = {*used != 0, *person != 0, static_cast<uint8_t>(*character), static_cast<uint8_t>(*color)};
    }
    const auto length = Number(numbers.back(), 1, static_cast<int>(matchsetup::kMostBytes));
    if (!length || in.size() - line - 1 < static_cast<size_t>(*length)) return "The moment is damaged.";
    auto read = matchsetup::read(in.substr(line + 1, static_cast<size_t>(*length)));
    if (!read.setup) return read.error;
    match.setup = std::move(*read.setup);
    // Nobody could say OK to the signs before the first turn, so one of them is a person until then.
    const auto used = std::find_if(match.players.begin(), match.players.end(), [](const auto& seat) { return seat.used; });
    if (used == match.players.end()) return "The moment is damaged.";
    match.watch = std::none_of(match.players.begin(), match.players.end(), [](const auto& seat) { return seat.used && seat.person; });
    if (match.watch) used->person = true;
    state.assign(in.begin() + static_cast<std::ptrdiff_t>(line + 1) + *length, in.end());
    return {};
}

// What the game does online when a match is out of step: the board as it was loaded, the state on it, and the turn
// from its beginning.
std::string PutState(CpuContext* ctx, uint32_t progress, const std::vector<uint8_t>& state) {
    if (const std::string problem = MatchState::Problem(state); !problem.empty()) return "The moment can't be used: " + problem + ".";
    const FsGuest::Stack stack(ctx);
    if (const uint32_t menu = Memory::Read32(progress + kMenu); menu != 0) Call(ctx, 0x801EC7C8u, {menu});    // MenuWindowUI::Close
    Call(ctx, 0x800CEEBCu, {Memory::Read32(progress + kManager)});    // GameManager::initBoard
    if (!MatchState::Restore(ctx, state)) return "The moment can't be used.";
    Call(ctx, 0x800BF238u, {progress});    // ResetAi
    Call(ctx, 0x800C07A0u, {progress});    // TurnRestoration
    if (const uint32_t status = Memory::Read32(progress + kStatus); status != 0) Call(ctx, 0x80122F14u, {status});    // PlayerStatusUI::SyncValue
    return {};
}

// ---- in a match ----

void ChangeMode(CpuContext* ctx, uint32_t progress, uint32_t mode, uint32_t then = ~0u) {
    const FsGuest::Stack stack(ctx);
    if (const uint32_t menu = Memory::Read32(progress + kMenu); menu != 0) Call(ctx, 0x801EC7C8u, {menu});    // MenuWindowUI::Close
    Call(ctx, 0x800C08E8u, {progress, mode, then, ~0u, 0});
}

uint32_t Squares() { return std::min(Memory::Read32(FsGuest::kPlaceNum), FsGuest::kPlaceCount); }
uint32_t PlaceOf(uint32_t square) { return FsGuest::kPlaces + square * FsGuest::kPlaceSize; }

void PutPiece(CpuContext* ctx, uint32_t progress, uint32_t square) {
    const uint32_t player = Memory::Read32(progress + kCurrent), piece = Memory::Read32(progress + kPieces + player * 4);
    const FsGuest::Stack stack(ctx);
    Call(ctx, 0x8007F748u, {FsGuest::kBoard, player, square});    // Gm::Board::Warp
    const uint32_t tile = Call(ctx, 0x8007C598u, {Memory::Read32(progress + kTiles), square});    // GameTileMap::GetTile
    Call(ctx, 0x800B5900u, {piece, tile, 0});    // GameChara::SetPosTile
    Call(ctx, 0x800B9E20u, {piece});             // RecalcPosTile
    Memory::Write32(Memory::Read32(progress + kWalk) + kWalkTile, tile);
}

// The first roll of a match readies the walk for all turns. Before it, a jump into a walk would stand still for ever.
void ReadyWalk(CpuContext* ctx, uint32_t progress) {
    const uint32_t walk = Memory::Read32(progress + kWalk);
    if (Memory::Read32(walk + kWalkStep) != ~0u) return;
    const FsGuest::Stack stack(ctx);
    Call(ctx, 0x8018F538u, {walk, kWalking});    // GPProcWalk::onEnter
}

// The number of a square, or the first of a kind. `lend` is the type that the player's own square gets if there is none.
std::string FindSquare(const std::string& wanted, uint32_t progress, uint32_t& square, std::optional<uint8_t>& lend) {
    if (const auto number = Number(wanted, 0, 999)) {
        square = static_cast<uint32_t>(*number);
        return square < Squares() ? "" : "This board has squares 0 to " + std::to_string(Squares() - 1) + ".";
    }
    const auto kind = std::find_if(kKinds.begin(), kKinds.end(), [&](const Kind& k) { return wanted == k.name; });
    const auto player = static_cast<uint8_t>(Memory::Read32(progress + kCurrent));
    for (uint32_t i = 0; i < Squares(); ++i) {
        const uint8_t type = Memory::Read8(PlaceOf(i) + FsGuest::kPlaceType), owner = Memory::Read8(PlaceOf(i) + kOwner);
        const bool shop = FsGuest::IsShop(kind->type);
        if (shop ? !FsGuest::IsShop(type) : type != kind->type && !(kind->type == 0x07 && type >= 0x07 && type <= 0x0A) && !(kind->type == 0x1C && type >= 0x1C && type <= 0x1F)) continue;
        if (shop && (wanted == "shop" ? owner < kSeats : owner >= kSeats || owner == player)) continue;
        square = i;
        return {};
    }
    if (!kind->lend) return "This board has no square like that now (" + wanted + ").";
    square = Memory::Read32(PlayerOf(player) + kSquare);
    lend = kind->type;
    return square < Squares() ? "" : "The player is on no square.";
}

std::string OnSquare(CpuContext* ctx, uint32_t progress, const std::string& wanted, bool land) {
    uint32_t square = 0;
    std::optional<uint8_t> lend;
    if (std::string problem = FindSquare(wanted, progress, square, lend); !problem.empty()) return problem;
    if (lend) {
        if (!land) return "This board has no square like that (" + wanted + ").";
        const uint32_t place = PlaceOf(square);
        g_lent = Lent{place, Memory::Read16(place), Memory::Read8(place + FsGuest::kPlaceType), false};
        Memory::Write16(place, *lend);
        Memory::Write8(place + FsGuest::kPlaceType, *lend);
    } else {
        PutPiece(ctx, progress, square);
    }
    if (land) Memory::Write32(progress + kStopKind, kStopAnyway);
    // The bank offers its stocks on arrival, which is the end of a walk. The walk then goes on to the stop by itself.
    const bool bank = land && Memory::Read8(PlaceOf(square) + FsGuest::kPlaceType) == kBank;
    if (bank) ReadyWalk(ctx, progress);
    ChangeMode(ctx, progress, bank ? kWalking : land ? kStop : kTurnMenu);
    return {};
}

std::string Win(CpuContext* ctx, uint32_t progress, uint32_t player) {
    if (Memory::Read8(PlayerOf(static_cast<int>(player)) + kActive) == 0) return "That player isn't in the match.";
    Memory::Write32(Memory::Read32(progress + kManager) + kExitMode, kToResults);
    Memory::Write32(progress + kRelief, 0);
    Memory::Write32(progress + kWinner, player);
    // The results put whoever reached the goal first, and the others by what they have.
    for (int i = 0; i < kSeats; ++i) Memory::Write8(PlayerOf(i) + kGoal, static_cast<uint32_t>(i) == player);
    {
        const FsGuest::Stack stack(ctx);
        Call(ctx, 0x800C168Cu, {progress, player});    // CalcCharaStandPos
    }
    ChangeMode(ctx, progress, kVictory, kMatchOver);
    return {};
}

} // namespace
bool LeaveMatch(CpuContext* ctx, uint32_t progress, bool toMainMenu) {
    const uint32_t mode = Memory::Read32(progress + kMode);
    if (mode < kTurnBegins || (mode >= kArcade && mode <= kArcadeEnds) || mode == kMatchOver) return false;
    const uint32_t manager = Memory::Read32(progress + kManager);
    {
        const FsGuest::Stack stack(ctx);
        Call(ctx, 0x800D321Cu, {manager});    // GameManager::StopBGM
    }
    Memory::Write32(manager + kExitMode, toMainMenu ? kToMainMenu : kToTitle);
    ChangeMode(ctx, progress, kMatchOver);
    return true;
}
namespace {

bool PersonsTurn(uint32_t progress) {
    const uint32_t player = Memory::Read32(progress + kCurrent);
    return Memory::Read32(progress + kMode) == kTurnMenu && Memory::Read8(progress + kModeIsNew) == 0 && player < kSeats &&
           Memory::Read32(InfoOf(static_cast<int>(player)) + (FsTestCpu::On() ? kComputerHere : kComputer)) == 0;
}

// ---- scripts ----
//
// FS_TEST_JUMP=FILE: the file holds "number command". A new number is a new command, and FILE.done gets the number
// and "done" or what is wrong. tools/jump.py writes and reads them.

void Scripts() {
    static const char* const path = std::getenv("FS_TEST_JUMP");
    if (path == nullptr) return;
    static const std::string answers = std::string(path) + ".done";
    static int last = [] {    // not again what an earlier run of the game did
        int number = 0;
        std::ifstream(answers) >> number;
        return number;
    }();
    static bool answered = true;
    int number = 0;
    std::string command;
    if (std::ifstream in(path); in >> number && number != last && std::getline(in, command)) {
        last = number;
        answered = false;
        if (std::string problem = Go(command); !problem.empty()) g_status = {Status::State::Failed, problem};
    }
    if (answered || g_status.state == Status::State::Waiting) return;
    answered = true;
    std::ofstream(answers + ".part", std::ios::trunc) << last << " " << (g_status.state == Status::State::Done ? "done" : g_status.text) << "\n";
    std::error_code error;
    fs::rename(answers + ".part", answers, error);
}
} // namespace

std::string Go(const std::string& command) {
    const std::string line = Trim(command);
    const size_t space = std::min(line.find(' '), line.size());
    const std::string verb = Lower(line.substr(0, space)), rest = Trim(line.substr(space)), low = Lower(rest);
    Wish wish;
    wish.command = line;
    if (Online()) return kNotOnline;

    if (verb == "match") {
        Match match;
        if (std::string problem = ReadMatch(rest, match); !problem.empty()) return problem;
        wish.match = g_last = std::move(match);
    } else if (verb == "load") {
        Match match;
        if (!matchsetup::isPlainName(rest)) return "Which moment?";
        if (std::string problem = ReadMoment(rest, match, wish.state); !problem.empty()) return problem;
        wish.match = std::move(match);
    } else if (verb == "save") {
        if (!matchsetup::isPlainName(rest)) return "A moment needs a name that a file can have.";
        if (Memory::Read32(kProgress) == 0) return "There is no match to save.";
        wish.act = [rest](CpuContext* ctx, uint32_t) { return SaveMoment(ctx, rest); };
    } else if (verb == "title") {
        if (Memory::Read32(kProgress) == 0) return "No match is being played.";
        wish.toTitle = true;
    } else if (verb == "arcade") {
        const auto game = Place(kArcadeGames, low);
        if (!game) return "The arcade games are round-the-blocks, memory-block, dart-of-gold and slurpodrome.";
        wish.act = [game = *game](CpuContext* ctx, uint32_t progress) {
            const uint32_t settings = FsMatchEntry::Settings();
            Memory::Write8(settings + kArcadeKind, static_cast<uint8_t>(game));
            Memory::Write8(settings + kOnlyBlocks, 0);
            ChangeMode(ctx, progress, kArcade);
            return std::string();
        };
    } else if (verb == "land" || verb == "stand") {
        if (!Number(low, 0, 999) && std::none_of(kKinds.begin(), kKinds.end(), [&](const Kind& k) { return low == k.name; })) {
            std::string names;
            for (const Kind& kind : kKinds) names += std::string(names.empty() ? "" : ", ") + kind.name;
            return "A square is a number, or one of: " + names + ".";
        }
        wish.act = [low, land = verb == "land"](CpuContext* ctx, uint32_t progress) { return OnSquare(ctx, progress, low, land); };
    } else if (verb == "card") {
        const auto card = Number(low, 1, kCards);
        if (!card) return "The venture cards are 1 to 128.";
        wish.act = [card = *card](CpuContext* ctx, uint32_t progress) {
            if (!FsModCards::Works(card)) return std::string("This card needs districts, which Easy Rules don't have.");
            ReadyWalk(ctx, progress);    // some cards move the player
            FsEventSquares::PlayCard(static_cast<uint32_t>(card));
            ChangeMode(ctx, progress, kCardStep);
            return std::string();
        };
    } else if (verb == "roll") {
        const auto roll = Number(low, 1, kMostRoll);
        if (!roll) return "A roll is 1 to 8.";
        wish.act = [roll = *roll](CpuContext*, uint32_t) {
            g_roll = roll;
            return std::string();
        };
    } else if (verb == "cash") {
        const auto parts = Split(low, ' ');
        const auto player = Number(parts[0], 1, kSeats), cash = parts.size() == 2 ? Number(parts[1], 0, kMostCash) : std::nullopt;
        if (!player || !cash) return "Give the player, 1 to 4, and the ready cash.";
        wish.act = [player = *player - 1, cash = *cash](CpuContext*, uint32_t) {
            Memory::Write32(PlayerOf(player) + kCash, static_cast<uint32_t>(cash));
            return std::string();
        };
    } else if (verb == "target") {
        const auto target = Number(low, 100, 999900);
        if (!target) return "The target is 100 to 999900.";
        wish.act = [target = *target](CpuContext*, uint32_t) {
            Memory::Write32(kBoardTarget, static_cast<uint32_t>(target));
            return std::string();
        };
    } else if (verb == "win") {
        const auto player = low.empty() ? std::optional(1) : Number(low, 1, kSeats);
        if (!player) return "The players are 1 to 4.";
        wish.act = [player = static_cast<uint32_t>(*player - 1)](CpuContext* ctx, uint32_t progress) { return Win(ctx, progress, player); };
    } else {
        return "\"" + verb + "\" is no command. There are match, arcade, land, stand, card, roll, cash, target, win, save, load and title.";
    }
    if (wish.act && Memory::Read32(kProgress) == 0) {
        if (!g_last) {
            Match match;
            if (std::string problem = ReadMatch("1", match); !problem.empty()) return problem;
            g_last = std::move(match);
        }
        wish.match = g_last;
        wish.match->watch = false;
    }
    g_wish = std::move(wish);
    g_status = {Status::State::Waiting, "Soon"};
    return {};
}

void Cancel() {
    if (g_wish) Finish(Status::State::Failed, "Cancelled.");
}

const Status& Now() { return g_status; }

void EveryFrame() {
    Scripts();
    if (!g_wish || Memory::Read32(kProgress) != 0) return;
    if (Online()) {    // a room has opened since the command
        Finish(Status::State::Failed, kNotOnline);
        return;
    }
    if (g_wish->toTitle) {
        Finish(Status::State::Done);
        return;
    }
    if (!g_wish->match || g_wish->started) return;
    if (!FsTestPlay::NotNow().empty()) {
        Wait("Waiting for the title screen or the main menu");
        return;
    }
    if (std::string problem = Leave(*g_wish->match); !problem.empty()) {
        Finish(Status::State::Failed, problem);
        return;
    }
    g_wish->started = true;
    Wait("Starting the match");
}

// The opening can be skipped, and before a turn menu some signs wait for OK.
uint32_t Buttons() {
    static uint32_t frame = 0;
    if (!g_wish || !g_wish->match) return 0;
    const uint32_t scenes = Memory::Read32(kScenes), progress = Memory::Read32(kProgress);
    const bool opening = !g_wish->started && scenes != 0 && Memory::Read32(scenes + kScene) == kOpening;
    if (!opening && !(g_wish->started && progress != 0 && Memory::Read32(progress + kMode) != kTurnMenu)) return 0;
    return ++frame % 16 < 4 ? kButtonA | (opening ? kButton2 : 0) : 0;
}

void BeforeFrame(CpuContext* ctx, uint32_t progress) {
    const uint32_t mode = Memory::Read32(progress + kMode);
    if (g_lent) {    // until the turn is over, because the square is looked at again on the way
        if (mode == kTurnEnds || mode == kTurnBegins) {
            Memory::Write16(g_lent->place, g_lent->loaded);
            Memory::Write8(g_lent->place + FsGuest::kPlaceType, g_lent->type);
            g_lent.reset();
        }
    }
    if (!g_wish) return;
    if (Online()) {
        Finish(Status::State::Failed, kNotOnline);
        return;
    }
    if (g_wish->toTitle || (g_wish->match && !g_wish->started)) {
        if (g_wish->left) return;
        g_wish->left = LeaveMatch(ctx, progress);
        Wait(g_wish->left ? "Leaving the match" : "Waiting for the arcade game to end");
        return;
    }
    if (g_wish->match && !g_wish->arrived) {
        const bool begins = mode == kTurnMenu || (mode == kTurnBegins && Memory::Read8(progress + kModeIsNew) != 0);
        if (!begins) return;
        g_wish->arrived = true;
        const bool watch = g_wish->match->watch;
        for (int i = 0; watch && i < kSeats; ++i) {    // the screens before needed somebody to say OK
            if (Memory::Read32(InfoOf(i) + kComputerHere) != 0) continue;
            Memory::Write32(InfoOf(i) + kComputer, 1);
            Memory::Write32(InfoOf(i) + kComputerHere, 1);
            Memory::Write32(InfoOf(i) + kPort, ~0u);
        }
        std::string problem;
        if (!g_wish->state.empty()) problem = PutState(ctx, progress, g_wish->state);
        if (!problem.empty()) Finish(Status::State::Failed, problem);
        else if (watch) Finish(Status::State::Done);
        if (watch || !g_wish || !g_wish->state.empty()) return;
    }
    if (!PersonsTurn(progress)) {
        Wait(g_wish->match ? "Starting the match" : "Waiting for a player's turn menu");
        return;
    }
    if (!g_wish->act) {
        Finish(Status::State::Done);
        return;
    }
    MatchLog::Event("test_menu", {});    // what follows is not by the rules
    const std::string problem = g_wish->act(ctx, progress);
    Finish(problem.empty() ? Status::State::Done : Status::State::Failed, problem);
}

int Rolled(uint32_t progress, int number) {
    if (g_roll == 0 || Memory::Read32(progress + kPrizeRoll) != 0) return number;    // for a venture card's prize
    Memory::Write32(kLastRoll, static_cast<uint32_t>(g_roll));
    return std::exchange(g_roll, 0);
}

void MatchEnding() {
    g_lent.reset();    // the board goes with the match
    g_roll = 0;
    if (g_wish && (!g_wish->match || g_wish->arrived) && !g_wish->toTitle) Finish(Status::State::Failed, "The match ended.");
}

// ---- the window ----

namespace {
std::string g_problem;    // with what was clicked last

// "change-of-suit" as "Change of suit"
std::string Label(std::string name) {
    std::replace(name.begin(), name.end(), '-', ' ');
    if (!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

void Do(const std::string& command) { g_problem = Go(command); }

// Asked once, before the menu can be used at all. Scripts don't use the window, so they aren't asked.
constexpr const char *kSection = "test_menu", *kUnderstood = "understood";

bool& Understood() {
    static bool understood = [] {
        try {
            return toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), kSection, kUnderstood, false);
        } catch (const std::exception&) {
            return false;    // no settings yet, or none that can be read
        }
    }();
    return understood;
}

void DrawWarning() {
    ImGui::TextWrapped("The test menu is for developing Suit Yourself. It changes matches in ways that the game wasn't made for, so it may break the game "
                       "or the match that you are playing.");
    ImGui::Spacing();
    if (!ImGui::Button("I understand")) return;
    Understood() = true;
    RuntimeConfigFile::WriteSetting(kSection, kUnderstood, "true");
}

void DrawMatch() {
    static std::vector<std::string> boards;
    static int board = 0, rules = 0, people = 1, target = 0, cash = 0;
    static std::array<int, kSeats> characters{0, 1, 2, 3};
    if (boards.empty() || ImGui::IsWindowAppearing()) {
        boards = matchsetup::boardNames();
        for (const auto& own : CustomBoards::List())
            if (const std::string name = NameOf(own); std::find(boards.begin(), boards.end(), name) == boards.end()) boards.push_back(name);
        board = std::min(board, static_cast<int>(boards.size()) - 1);
    }
    const float wide = ImGui::GetFontSize() * 14.0f, narrow = ImGui::GetFontSize() * 9.0f;
    ImGui::SetNextItemWidth(wide);
    if (ImGui::BeginCombo("Board", boards[static_cast<size_t>(board)].c_str())) {
        for (int i = 0; i < static_cast<int>(boards.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(boards[static_cast<size_t>(i)].c_str(), i == board)) board = i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    const bool original = board < static_cast<int>(matchsetup::boardNames().size());
    ImGui::BeginDisabled(!original);    // a custom board has its own
    ImGui::SetNextItemWidth(narrow);
    ImGui::Combo("Rules", &rules, "Standard\0Easy\0");
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(narrow);
    ImGui::InputInt("Target (0: the board's own)", &target, 1000);
    ImGui::SetNextItemWidth(narrow);
    ImGui::InputInt("Ready cash (0: the board's own)", &cash, 500);
    ImGui::SetNextItemWidth(narrow);
    ImGui::SliderInt("People; the others are computer players", &people, 0, kSeats);
    const auto& names = FsMods::CharacterNames();
    for (int i = 0; i < kSeats; ++i) {
        int& character = characters[static_cast<size_t>(i)];
        ImGui::PushID(i);
        ImGui::SetNextItemWidth(narrow);
        if (ImGui::BeginCombo("##character", Label(names[static_cast<size_t>(character)]).c_str())) {
            for (int k = 0; k < kCharacters; ++k) {
                if (!ImGui::Selectable(Label(names[static_cast<size_t>(k)]).c_str(), k == character)) continue;
                // No two players can have the same one, so they swap.
                if (const auto other = std::find(characters.begin(), characters.end(), k); other != characters.end()) *other = character;
                character = k;
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        if (i % 2 == 0) ImGui::SameLine();
    }
    if (ImGui::Button("Start this match")) {
        std::string command = "match " + (original ? std::to_string(board + 1) : boards[static_cast<size_t>(board)]) + ", people=" + std::to_string(people) + ", characters=";
        for (size_t i = 0; i < characters.size(); ++i) command += (i ? "/" : "") + names[static_cast<size_t>(characters[i])];
        if (original) command += rules == 1 ? ", rules=easy" : ", rules=standard";
        if (target > 0) command += ", target=" + std::to_string(target);
        if (cash > 0) command += ", cash=" + std::to_string(cash);
        Do(command);
    }
}

void DrawPlaces() {
    ImGui::TextWrapped("These happen in a player's next turn menu. If no match is being played, one starts.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Arcade game");
    for (size_t i = 0; i < kArcadeGames.size(); ++i) {
        if (i % 2 != 0) ImGui::SameLine();
        if (ImGui::Button(kArcadeLabels[i])) Do(std::string("arcade ") + kArcadeGames[i]);
    }
    const float narrow = ImGui::GetFontSize() * 9.0f;
    static int kind = 0, number = 0, card = 1, roll = 1, player = 1, cash = 1000, target = 10000;
    const auto row = [&](const char* id, int& value, int least, int most) {
        ImGui::SetNextItemWidth(narrow);
        ImGui::InputInt(id, &value);
        value = std::clamp(value, least, most);
        ImGui::SameLine();
    };
    ImGui::TextUnformatted("Square");
    ImGui::SetNextItemWidth(narrow);
    if (ImGui::BeginCombo("##kind", Label(kKinds[static_cast<size_t>(kind)].name).c_str())) {
        for (int i = 0; i < static_cast<int>(kKinds.size()); ++i)
            if (ImGui::Selectable(Label(kKinds[static_cast<size_t>(i)].name).c_str(), i == kind)) kind = i;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Land on one")) Do(std::string("land ") + kKinds[static_cast<size_t>(kind)].name);
    row("##square", number, 0, static_cast<int>(FsGuest::kPlaceCount) - 1);
    if (ImGui::Button("Land on this number")) Do("land " + std::to_string(number));
    ImGui::SameLine();
    if (ImGui::Button("Stand there")) Do("stand " + std::to_string(number));
    ImGui::TextUnformatted("Venture card");
    row("##card", card, 1, kCards);
    if (ImGui::Button("Play this card")) Do("card " + std::to_string(card));
    ImGui::TextUnformatted("Next roll");
    row("##roll", roll, 1, kMostRoll);
    if (ImGui::Button("Roll this next")) Do("roll " + std::to_string(roll));
    ImGui::TextUnformatted("Target");
    row("##target", target, 100, 999900);
    if (ImGui::Button("Set the target")) Do("target " + std::to_string(target));
    ImGui::TextUnformatted("Player");
    row("##player", player, 1, kSeats);
    if (ImGui::Button("Wins now")) Do("win " + std::to_string(player));
    row("##cash", cash, 0, kMostCash);
    if (ImGui::Button("Give this ready cash")) Do("cash " + std::to_string(player) + " " + std::to_string(cash));
}

void DrawMoments() {
    ImGui::TextWrapped("A moment is the whole match as a turn begins. Save one before something you want to try again.");
    static std::array<char, 64> name{};
    static std::vector<std::string> names;
    static Status::State seen = Status::State::Idle;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
    ImGui::InputText("##name", name.data(), name.size());
    ImGui::SameLine();
    if (ImGui::Button("Save this moment")) Do("save " + std::string(name.data()));
    if (ImGui::IsWindowAppearing() || std::exchange(seen, g_status.state) != g_status.state) names = MomentNames();
    for (const std::string& moment : names) {
        ImGui::PushID(moment.c_str());
        if (ImGui::Button("Go there")) Do("load " + moment);
        ImGui::SameLine();
        ImGui::TextUnformatted(moment.c_str());
        ImGui::PopID();
    }
}
} // namespace

void DrawWindow() {
    if (!Understood()) return DrawWarning();
    if (Online()) {
        g_problem.clear();
        ImGui::TextWrapped("%s", kNotOnline);
        return;
    }
    // First, so that it stays in sight.
    if (!g_problem.empty()) {
        ImGui::TextWrapped("%s", g_problem.c_str());
    } else if (g_status.state == Status::State::Waiting) {
        ImGui::TextWrapped("%s...", g_status.text.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Cancel")) Cancel();
    } else {
        ImGui::TextWrapped("%s", g_status.state == Status::State::Failed ? g_status.text.c_str() : "Jump straight to what you want to try.");
    }
    ImGui::Separator();
    if (!ImGui::BeginTabBar("pages")) return;
    for (const auto& [name, draw] : {std::pair{"Match", &DrawMatch}, std::pair{"Within a match", &DrawPlaces}, std::pair{"Saved moments", &DrawMoments}}) {
        if (!ImGui::BeginTabItem(name)) continue;
        ImGui::Spacing();
        draw();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

} // namespace FsJump
