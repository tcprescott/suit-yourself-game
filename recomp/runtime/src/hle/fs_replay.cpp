// Plays a match again. The game can already take every decision from a log instead of from the players, which is how
// a match with others over the network and the tutorial work. So a replay is the same seed, the same match settings
// and the decisions of the match log, handed over one at a time.
//
// The game's screens also use its random numbers, a different amount each time, so the random state is put back at
// each decision. What follows from a decision is then what followed the first time.
//
// The player saw this match before, or it isn't even theirs, so it leaves their save alone: from its start until the
// menus open again nothing is written, and then the save data in memory is as it was before. That covers a quick save,
// the end of the player's own quick save, records and unlocks, also after the players took over.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>

#include "abi_bridge.h"
#include "fs_chatter.h"
#include "fs_match_log.h"
#include "fs_match_setup.h"
#include "fs_menu.h"
#include "fs_online_arcade.h"
#include "fs_online_match.h"
#include "fs_recording.h"
#include "fs_replay.h"
#include "fs_seats.h"
#include "fs_shared_replay.h"
#include "fs_trades.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace Replay {
namespace {

constexpr uint32_t kRandomState = 0x80814D68u;
constexpr uint32_t kVolatileFlags = 0x8081727Cu, kMatchSettings = 0x214u;
constexpr uint32_t kChat = 0x22E;                   // in the match settings
constexpr std::size_t kMostListed = 10;
constexpr uint32_t kLongestPause = 90;              // frames; a player who thought longer is not waited for
constexpr uint32_t kUsersSave = 0x804AC788u + 0x18u, kUsersSaveSize = 10 * 0xE780u;    // Flag::SaveData: ten users
constexpr uint32_t kBoardList = 7, kMainMenu = 12;  // the screens' numbers
constexpr int kModeArcade = 124;                     // a button in an arcade game
constexpr int kModeMessage = 132;                   // a message that waits for a button, or closes by itself after a while
constexpr uint32_t kReadingTime = 60;               // frames that a message stays when the recording has no button for it
constexpr uint32_t kGiveUp = 3600;                  // frames in which the game took no decision
constexpr uint32_t kArcadePause = 40, kArcadeGiveUp = 1800;    // frames that an arcade game waits for a button

std::mutex g_lock;                  // for g_wanted, which the "Match log" window sets
std::string g_wanted;               // the log to play in the next match
bool g_wantedAtOnce = false;        // it starts from the list of replays, not through Free Play
Recording g_recording;
std::atomic<bool> g_playing{false};    // the window reads this one too
std::size_t g_next = 0;
uint32_t g_clock = 0, g_taken = 0;  // frames of this match, and the one of the last decision
uint32_t g_lastBid = 0;             // in an auction of an online match
bool g_extra = false;               // what was offered last closes a message, and is not part of the recording
uint32_t g_messageSince = 0;        // when the game first asked about such a message, or 0
std::size_t g_arcades = 0;          // how many arcade games opened
uint32_t g_arcadeWaits = 0;         // frames since the last button in one: g_clock stands still there
uint32_t g_log = 0;                 // the Game::GameLog that the game reads decisions from

// What the player had before the replay, which comes back when the menus open.
bool g_isReplay = false, g_over = false, g_atOnce = false;
std::vector<uint8_t> g_ownSave, g_ownSettings;

std::vector<uint8_t> Copy(uint32_t address, uint32_t size) {
    const uint8_t* bytes = Memory::GetPointer(address, size);
    return {bytes, bytes + size};
}
void PutBack(uint32_t address, std::vector<uint8_t>& bytes) {
    if (!bytes.empty()) std::memcpy(Memory::GetPointer(address, static_cast<uint32_t>(bytes.size())), bytes.data(), bytes.size());
    bytes.clear();
}

void SetRandom(const uint32_t (&state)[4]) {
    for (uint32_t i = 0; i < 4; ++i) Memory::Write32(kRandomState + i * 4, state[i]);
}

// `over`: the match is taken down too.
void Stop(const char* why, bool over = false) {
    g_playing = false;
    if (!over) SharedReplay::HandOver();
    FsTrades::ClearForMatch();
    RT_LOG(RT_TAG_RUNTIME) << "Replay: " << why << " after " << g_next << " of " << g_recording.decisions.size() << " decisions" << std::endl;
}

// The players have to know that it's their turn now.
void StopEarly(const char* why, const char* explanation) {
    Stop(why);
    FsMenu::OpenWindow("Replay", [explanation] {
        ImGui::TextWrapped("%s", explanation);
        ImGui::TextUnformatted("The replay ends here. The players can take the match from this point.");
    });
}

// Game::GameLog keeps a ring of entries: size, unused, and the decision. This makes it hold just one.
void Put(const uint8_t (&data)[kDecisionSize]) {
    const uint32_t ring = Memory::Read32(g_log + 0x28), start = Memory::Read32(ring + 0x10);
    Memory::Write32(ring + 0x14, start + kDecisionSize + 8);
    Memory::Write32(ring + 0x18, start);
    Memory::Write32(start, kDecisionSize);
    Memory::Write32(start + 4, 0);
    for (uint32_t i = 0; i < kDecisionSize; ++i) Memory::Write8(start + 8 + i, data[i]);
    Memory::Write32(ring + 0xC, 1);
}

// Nothing is offered while the game looks for players who left: it would look them up in a connection that isn't there.
void TakeBack() {
    if (g_playing && g_log != 0) Memory::Write32(Memory::Read32(g_log + 0x28) + 0xC, 0);
}

void Offer() {
    if (!g_playing || g_log == 0) return;
    if (g_next == g_recording.decisions.size()) {
        Stop("it is over; the players take the match from here");
        return;
    }
    const uint32_t ring = Memory::Read32(g_log + 0x28);
    if (Memory::Read32(ring + 0xC) != 0) return;
    const Recorded& next = g_recording.decisions[g_next];
    if (Mode(next) == kModeArcade) return;    // Asked hands these over
    if (const auto end = SharedReplay::AuctionWillEnd(); end && next.frame > *end) return;    // it is for after the auction
    const uint32_t last = g_next == 0 ? 0 : g_recording.decisions[g_next - 1].frame;
    if (g_clock - g_taken < std::min(next.frame - last, kLongestPause)) return;
    Put(next.data);
    g_extra = false;
}

// The game asks for this player's decision. Messages can close by themselves, so there may be one more or one less of
// those than in the recording.
void Asked(int mode, int player) {
    if (!g_playing || g_log == 0 || g_next == g_recording.decisions.size()) return;
    const auto wanted = [&](std::size_t i) {
        return i < g_recording.decisions.size() && Mode(g_recording.decisions[i]) == mode && static_cast<int8_t>(g_recording.decisions[i].data[5]) == player;
    };
    if (mode == kModeArcade) {
        ++g_arcadeWaits;
        if (g_arcadeWaits > kArcadeGiveUp) StopEarly("an arcade game went another way", "This arcade game went another way than the first time.");
        else if (wanted(g_next) && g_arcadeWaits > kArcadePause) Put(g_recording.decisions[g_next].data);
        return;
    }
    if (wanted(g_next)) {
        g_messageSince = 0;
        return;
    }
    // Arcade games close some of their messages by themselves too. In an online match there are more such windows.
    const auto mayBeMissing = [](int mode) { return mode == kModeMessage || mode == kModeArcade || (g_recording.shared && OnlineMatch::IsLoose(mode)); };
    std::size_t next = g_next;
    while (next < g_recording.decisions.size() && mayBeMissing(Mode(g_recording.decisions[next]))) ++next;
    if (next != g_next && wanted(next)) {
        g_next = next;
        Memory::Write32(Memory::Read32(g_log + 0x28) + 0xC, 0);
        Offer();
    } else if (mode == kModeMessage) {
        if (g_messageSince == 0) g_messageSince = g_clock;
        if (g_clock - g_messageSince < kReadingTime) return;
        const uint8_t close[kDecisionSize] = {0, kModeMessage, 0, 0, 1, static_cast<uint8_t>(player), 0, 0, 0, 0, 0xFF};
        Put(close);
        g_extra = true;
    }
}

// The game used the decision that was offered.
void Taken() {
    if (!g_playing) return;
    g_messageSince = g_arcadeWaits = 0;
    if (g_extra) {
        g_extra = false;
        return;
    }
    if (g_recording.shared) SharedReplay::Taken(Mode(g_recording.decisions[g_next]));
    else SetRandom(g_recording.decisions[g_next].random);
    ++g_next;
    g_taken = g_clock;
}

uint32_t LogInput(uint32_t progress, int player) {
    if (!g_playing || g_log == 0) return 0;
    if (player < 0) player = static_cast<int>(Memory::Read32(progress + 0x408u));
    return player >= 0 && player < 7 ? Memory::Read32(progress + 0x2D0u + static_cast<uint32_t>(player) * 4) : 0;
}

// Whether the log has the start of its match. That is in its first line, which never changes.
bool Playable(const std::filesystem::path& path) {
    static std::mutex lock;    // the game's list and the "Match log" window both ask
    static std::map<std::filesystem::path, bool> known;
    const std::lock_guard guard(lock);
    if (const auto it = known.find(path); it != known.end()) return it->second;
    std::ifstream file(path, std::ios::binary);
    std::string line;
    if (!std::getline(file, line) || file.eof()) return false;    // still being written, perhaps
    return known[path] = WhyNot(line).empty();
}

// The matches that can be played again, newest first: their names start with the date.
std::vector<std::filesystem::path> Recordings(bool* leftOut = nullptr) {
    std::vector<std::filesystem::path> logs, found;
    std::error_code error;
    for (std::filesystem::directory_iterator it(MatchLog::Folder(), error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".jsonl") logs.push_back(it->path());
    std::sort(logs.begin(), logs.end(), [](const auto& a, const auto& b) { return a.filename() > b.filename(); });
    for (const auto& path : logs) {
        if (found.size() == kMostListed) break;
        if (Playable(path)) found.push_back(path);
        else if (leftOut != nullptr) *leftOut = true;
    }
    return found;
}

void NotPlayed(const std::string& path, const std::string& why) {
    RT_LOG(RT_TAG_RUNTIME) << "Replay: " << path << " was not played: " << why << std::endl;
    FsMenu::OpenWindow("Replay", [name = RuntimeConfigFile::PathToUtf8(RuntimeConfigFile::PathFromUtf8(path).stem()), why] {
        ImGui::TextWrapped("The match \"%s\" can't be played again:", name.c_str());
        ImGui::TextWrapped("%s.", why.c_str());
    });
}

} // namespace

void MatchStarting() {
    g_playing = false;
    g_log = 0;
    SharedReplay::Clear();
    OnlineArcade::End();    // the last match may have been left in the middle of one
    // Another match right after a replay's results counts again.
    if (g_isReplay) PutBack(kUsersSave, g_ownSave);
    g_isReplay = g_over = false;
    std::string path;
    bool atOnce;
    {
        const std::lock_guard lock(g_lock);
        path.swap(g_wanted);
        atOnce = std::exchange(g_wantedAtOnce, false);
    }
    static bool asked = false;
    if (const char* test = std::getenv("FS_TEST_REPLAY"); test != nullptr && !asked) path = test;
    asked = true;
    if (path.empty()) return;
    g_recording = {};
    const std::string wrong = Read(RuntimeConfigFile::PathFromUtf8(path), g_recording);
    const uint32_t flags = Memory::Read32(kVolatileFlags);
    if (!wrong.empty() || flags == 0) {
        NotPlayed(path, wrong);
        return;
    }
    // Its board, scripts and ready cash. A preset that was picked for this match makes way.
    FsMatchSetup::Clear();
    if (!g_recording.setup.empty()) {
        const auto setup = matchsetup::read(g_recording.setup);
        const std::string problem = setup.setup ? FsMatchSetup::Use(*setup.setup, FsMatchSetup::From::NextMatch) : setup.error;
        if (!problem.empty()) {
            NotPlayed(path, problem);
            return;
        }
    }
    g_isReplay = true;
    g_atOnce = atOnce;
    g_ownSave = Copy(kUsersSave, kUsersSaveSize);
    if (g_ownSettings.empty()) g_ownSettings = Copy(flags + kMatchSettings, kMatchSettingsSize);
    for (uint32_t i = 0; i < kMatchSettingsSize; ++i) Memory::Write8(flags + kMatchSettings + i, g_recording.settings[i]);
    SetRandom(g_recording.seed);
    g_next = 0;
    g_clock = g_taken = g_lastBid = g_messageSince = g_arcadeWaits = 0;
    g_arcades = 0;
    g_extra = false;
    g_playing = true;
    if (g_recording.shared) SharedReplay::Start(*g_recording.shared, std::to_array(g_recording.seed));
    FsTrades::SetForMatch(g_recording.tradeOffers);
    FsChatter::SetShared(static_cast<matchsetup::Chat>(std::min<uint8_t>(g_recording.settings[kChat], 2)));
    RT_LOG(RT_TAG_RUNTIME) << "Replay: playing " << path << ", " << g_recording.decisions.size() << " decisions" << std::endl;
}

void BeforeStep() {
    if (!SharedReplay::BeforeStep()) return;
    g_lastBid = g_clock;
    // Long waits are cut short, so an auction can end before all the presses in it were used. They changed nothing.
    const auto left = [](const Recorded& decision) { return OnlineMatch::IsLoose(Mode(decision)) && decision.frame <= SharedReplay::AuctionEnded(); };
    const std::size_t next = g_next;
    while (g_next < g_recording.decisions.size() && left(g_recording.decisions[g_next])) ++g_next;
    if (g_next == next) return;
    TakeBack();
    g_extra = false;
}

void BeforeFrame(uint32_t progress) {
    if (!g_playing) return;
    ++g_clock;
    const uint32_t input = Memory::Read32(progress + 0x2D0u);
    g_log = input == 0 ? 0 : Memory::Read32(input + 0x44u);
    if (g_clock - std::max(g_taken, g_lastBid) > kGiveUp) {
        StopEarly("the match went another way", "The match went another way than the first time.");
        return;
    }
    for (const auto& [decisions, player] : g_recording.conceded)
        if (g_next != decisions) continue;
        else if (!g_recording.shared) FsSeats::Concede(player);    // again does nothing
        else if (!FsSeats::Conceded(player)) FsSeats::ConcedeNow(player);    // also for a seat on another computer
    Offer();
}

void MatchEnding() {
    if (g_playing) Stop("the match ended", true);
    g_log = 0;
    g_over = true;
}

void ArcadeOpens() {
    if (g_playing && g_recording.shared) {
        g_arcadeWaits = 0;
        if (const auto layout = SharedReplay::ArcadeOpens()) return OnlineArcade::Begin(*layout);
        StopEarly("the log has no layout for an arcade game", "The log ends before this arcade game was over, so it doesn't have how the game was laid out.");
    }
    uint32_t seed = std::random_device{}() & 0x7FFFFFFFu;    // the log keeps signed numbers
    if (g_playing) {
        if (g_arcades < g_recording.arcades.size()) seed = g_recording.arcades[g_arcades++];
        else StopEarly("the log has no seed for an arcade game", "This log is from an older version, which didn't keep how arcade games are laid out.");
    }
    g_arcadeWaits = 0;
    const uint8_t bytes[] = {static_cast<uint8_t>(seed >> 24), static_cast<uint8_t>(seed >> 16), static_cast<uint8_t>(seed >> 8), static_cast<uint8_t>(seed)};
    OnlineArcade::Begin(netplay::sha256(bytes, sizeof bytes));
    MatchLog::Event("arcade_opens", {{"seed", static_cast<int>(seed)}});
}

// A match that went back to an earlier point can have asked the same question twice. Its last answer stays.
std::optional<FsAudience::Votes> AudienceVotes(uint32_t number) {
    if (!g_playing) return std::nullopt;
    auto& all = g_recording.audience;
    const auto is = [number](const auto& each) { return each.first == number; };
    const auto found = std::find_if(all.begin(), all.end(), is);
    if (found == all.end()) return FsAudience::Votes{};
    const FsAudience::Votes votes = found->second;
    if (std::count_if(all.begin(), all.end(), is) > 1) all.erase(found);
    return votes;
}

bool IsReplay() { return g_isReplay; }
bool Playing() { return g_playing; }

uint32_t MenuOpens(uint32_t scene) {
    if (!g_over) return scene;
    if (g_isReplay) {
        PutBack(kUsersSave, g_ownSave);
        // After the results comes the choice of a board, for players who came through Free Play.
        if (g_atOnce && scene == kBoardList) scene = kMainMenu;
    }
    if (const uint32_t flags = Memory::Read32(kVolatileFlags); flags != 0) PutBack(flags + kMatchSettings, g_ownSettings);
    g_isReplay = g_over = false;
    SharedReplay::Clear();
    return scene;
}

std::vector<Match> Matches() {
    std::vector<Match> matches;
    for (const auto& path : Recordings()) matches.push_back({RuntimeConfigFile::PathToUtf8(path), RuntimeConfigFile::PathToUtf8(path.stem())});
    return matches;
}
bool PlayNext(const std::string& path, bool atOnce) {
    if (!path.empty()) {
        Recording recording;
        if (const std::string wrong = Read(RuntimeConfigFile::PathFromUtf8(path), recording); !wrong.empty()) {
            NotPlayed(path, wrong);
            return false;
        }
    }
    const std::lock_guard lock(g_lock);
    g_wanted = path;
    g_wantedAtOnce = atOnce;
    return true;
}

void DrawSettings() {
    static std::vector<std::filesystem::path> recordings;
    static bool leftOut = false;
    static double read = -1;
    if (read < 0 || ImGui::GetTime() - read > 2) {
        leftOut = false;
        recordings = Recordings(&leftOut);
        read = ImGui::GetTime();
    }
    ImGui::TextUnformatted("Play a match again");
    if (g_playing) {
        ImGui::TextUnformatted("A replay is running. Leave the match to end it.");
        return;
    }
    if (recordings.empty()) ImGui::TextUnformatted("No logged matches yet.");
    std::string wanted;
    {
        const std::lock_guard lock(g_lock);
        wanted = g_wanted;
    }
    for (const auto& path : recordings) {
        const std::string name = RuntimeConfigFile::PathToUtf8(path), label = RuntimeConfigFile::PathToUtf8(path.stem());
        if (ImGui::RadioButton(label.c_str(), wanted == name)) PlayNext(wanted == name ? "" : name);
    }
    if (leftOut) ImGui::TextUnformatted("Some logs are not listed: of matches that went on from a quick save, and of online matches before version 0.3.0.");
    ImGui::TextUnformatted("A replay changes nothing in your save.");
    if (!wanted.empty()) ImGui::TextUnformatted("Now start any Free Play match: it will be this one. Click it again to change your mind.");
}

} // namespace Replay

// Game::GameProgress::GetCurrentInput(bool*, player, mode): who decides. In a replay it is always the log.
extern "C" void FS_ReplayInput(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800BF01Cu);
    if (const uint32_t input = Replay::LogInput(ctx->gpr[3], static_cast<int>(ctx->gpr[5])); input != 0) {
        if (ctx->gpr[4] != 0) Memory::Write8(ctx->gpr[4], 0);
        ctx->gpr[3] = input;
        return;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00BF01C, FS_ReplayInput, "FS_ReplayInput");

// Game::GameInputLog::getInputProc(mode, data, ui): is there a decision for this?
extern "C" void FS_ReplayAsked(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8009915Cu);
    const int mode = static_cast<int>(ctx->gpr[4]), player = static_cast<int>(Memory::Read32(ctx->gpr[3] + 0x30u));
    Replay::Asked(mode, player);
    OnlineMatch::Asked(Memory::Read32(ctx->gpr[3] + 0x44u), mode, player);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF009915C, FS_ReplayAsked, "FS_ReplayAsked");

// Game::GameInputLog::backInputProc(mode, data): takes the used decision off the log.
extern "C" void FS_ReplayTaken(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80099250u);
    const uint32_t data = ctx->gpr[5];
    const int player = static_cast<int>(Memory::Read32(ctx->gpr[3] + 0x30u));
    (*next)(ctx);
    if (data == 0) return;
    if (OnlineMatch::Playing()) {
        MatchLog::Decision(data);
        OnlineMatch::Taken(player);
        return;
    }
    if (!Replay::g_playing) return;
    Replay::Taken();
    MatchLog::Decision(data);
    Replay::Offer();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0099250, FS_ReplayTaken, "FS_ReplayTaken");

// Game::GameWiFiMng::PostExec(): throws away what came from players who left, and nobody is connected in a replay.
extern "C" void FS_ReplayAfterFrame(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x801D07E0u);
    Replay::TakeBack();
    (*next)(ctx);
    Replay::Offer();
}
REGISTER_NATIVE_WRAPPER_AS(0xF01D07E0, FS_ReplayAfterFrame, "FS_ReplayAfterFrame");

// SaveLoad::NowSaving::Write(task, int, users): starts writing the save file. Those who wait for its end see that there
// is nothing to wait for.
extern "C" void FS_ReplaySaves(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80216400u);
    if (!Replay::IsReplay()) (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0216400, FS_ReplaySaves, "FS_ReplaySaves");
