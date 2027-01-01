#include "fs_online_room.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <toml.hpp>

#include "fs_online.h"
#include "fs_online_match.h"
#include "fs_online_return.h"
#include "fs_turn_limit.h"
#include "fs_online_watch.h"
#include "fs_quick_chat.h"
#include "memory.h"
#include "netplay/client.h"
#include "netplay/delivery.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace OnlineRoom {
namespace {

using netplay::Bytes;
using netplay::kEveryone;
using netplay::kHostId;

// The first byte of what games send each other. OnlineMatch has the numbers below 100.
constexpr uint8_t kOptions = 100;    // from the host: u16 seconds for a decision
constexpr uint8_t kPause = 101;      // for the host: u8 whether they want a pause; from the host: u8 a bit for each who does
constexpr uint8_t kPhrase = 108;     // u8 a phrase of QuickChat
constexpr uint8_t kWatchBegin = 105, kWatchPiece = 106;    // for OnlineWatch
constexpr int kMostSeconds = 3600;    // as in a match setup

std::unique_ptr<netplay::Client> g_client;
std::recursive_mutex g_lock;    // hold it to use g_client
using Guard = std::lock_guard<std::recursive_mutex>;

// Everything that is for all goes through this. It makes up for what a broken connection or a server that stopped has
// lost, and its messages also tell the others that this player is still there: the room can take long to learn that a
// player's connection is gone, and answers our pings itself.
netplay::Delivery g_mail;    // hold g_lock
// Who we are in this room. The connection forgets it when it ends.
struct Place {
    bool open = false;
    uint8_t id = kEveryone;
    std::string code;
};
Place g_place;    // hold g_lock
OnlineReturn::Way g_way;
std::array<bool, netplay::kMaxPlayers> g_away{};    // their seats wait for them
uint8_t g_going = 0;             // a bit for each player who has left, when the host hasn't said yet up to where they count
bool g_locked = false;           // the match runs, or is about to
bool g_banned = false;           // somebody, in this room
using Clock = std::chrono::steady_clock;
constexpr auto kTellEvery = std::chrono::seconds(15), kLongestSilence = std::chrono::seconds(60);
std::optional<Clock::time_point> g_unlockBy;    // on a host that has come back into a room without a match
constexpr auto kUnlockAfter = std::chrono::seconds(20);
std::array<Clock::time_point, netplay::kMaxPlayers> g_heard;

// What the players of a match should know, for a few seconds each.
struct Told {
    FsMatchLines::Line line;
    Clock::time_point until;
};
constexpr auto kNewsTime = std::chrono::seconds(10);
constexpr std::size_t kMostNews = 4;
std::vector<Told> g_news;
bool g_asks = false;    // to watch, and the host has not answered

// Sends what is due. Hold g_lock.
void SendMail() {
    g_mail.poll([](uint8_t to, const Bytes& message) { return g_client->inRoom() && g_client->send(to, message.data(), message.size()); });
}

// Keeps the connection alive while the game stands still, as when it loads a match on a slow computer.
struct Keeper {
    std::atomic<bool> stop{false};
    std::thread thread;
    void start() {
        if (thread.joinable()) return;
        thread = std::thread([this] {
            while (!stop) {
                {
                    const Guard lock(g_lock);
                    g_client->poll();
                    SendMail();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
    }
    ~Keeper() {
        stop = true;
        if (thread.joinable()) thread.join();
    }
} g_keeper;

std::array<std::string, netplay::kMaxPlayers> g_players;
std::array<std::string, netplay::kMaxPlayers> g_said;    // what they call themselves
std::string g_problem, g_name;
bool g_hostIsNewer = false;
uint32_t g_changes = 0;
int g_seconds = 0, g_extraSeconds = OnlineTimer::kExtra, g_extraEvery = OnlineTimer::kEvery;
uint8_t g_wants = 0;          // a pause; a bit for each player
std::string g_testFile;    // see StartTest
std::string g_typed, g_watchable;    // rooms, for TakeWatchable

std::optional<netplay::Listing> g_listing;    // what our room should say in the public list
bool g_told = false, g_asked = false;         // the server knows of it, and hasn't answered yet
Clock::time_point g_entered;
constexpr auto kFeaturesTime = std::chrono::seconds(5);    // a server that has a list says so right away

bool HasList() { return g_client && (g_client->features() & netplay::kFeatureList) != 0; }
void TellList() {
    if (!IsHost() || !HasList()) return;
    if (g_listing) g_told = g_asked = g_client->listRoom(*g_listing);
    else if (std::exchange(g_told, false)) g_client->unlistRoom();
}

// Nothing of the room that was, except that the connection may know the way back.
void Clear() {
    g_players.fill({});
    g_said.fill({});
    QuickChat::Forget();
    g_wants = 0;
    g_mail.begin(kEveryone);
    g_place = {};
    g_way.Stop();
    g_away.fill(false);
    g_going = 0;
    g_locked = g_banned = false;
    g_unlockBy.reset();
}

netplay::Client& Fresh() {
    if (!g_client) {
        netplay::ClientConfig settings = FsOnline::ClientSettings();
        settings.features = netplay::kFeatureList | netplay::kFeatureWatch | netplay::kFeatureReturn;
        g_client = std::make_unique<netplay::Client>(settings);
    }
    g_client->leave();
    Clear();
    g_listing.reset();
    g_told = g_asked = false;
    g_problem.clear();
    g_asks = false;
    g_watchable.clear();
    g_hostIsNewer = false;
    ++g_changes;
    g_keeper.start();
    return *g_client;
}

Bytes Options() { return {kOptions, static_cast<uint8_t>(g_seconds >> 8), static_cast<uint8_t>(g_seconds),
                          static_cast<uint8_t>(g_extraSeconds >> 8), static_cast<uint8_t>(g_extraSeconds), static_cast<uint8_t>(g_extraEvery)}; }
void SendOptions(uint8_t to) { Send(to, Options()); }

// On the host, and in the room of whoever plays on alone.
void SetWant(uint8_t player, bool pause) {
    const uint8_t before = g_wants;
    g_wants = static_cast<uint8_t>(pause ? g_wants | 1u << player : g_wants & ~(1u << player));
    if (g_wants != before && IsHost()) Send(kEveryone, {kPause, g_wants});
}

// Two players can have the same name, such as the one that everybody has at first. Then the later one gets a number.
void NamePlayer(std::size_t player, const std::string& name) {
    constexpr std::size_t kMost = 10;    // that the match shows
    g_said[player] = Harmless(name);
    for (std::size_t i = 0; i < g_said.size(); ++i) {
        g_players[i] = g_said[i];
        if (g_said[i].empty() || std::find(g_said.begin(), g_said.begin() + static_cast<std::ptrdiff_t>(i), g_said[i]) == g_said.begin() + static_cast<std::ptrdiff_t>(i)) continue;
        std::string& shown = g_players[i];
        if (shown.size() > kMost - 2) {
            shown.resize(kMost - 2);
            while (!shown.empty() && (static_cast<uint8_t>(shown.back()) & 0x80) != 0) shown.pop_back();    // half a letter
        }
        shown += " " + std::to_string(i + 1);
    }
}

void Arrived(uint8_t from, const Bytes& data, uint32_t number) {
    const bool known = from < g_players.size();
    --g_changes;
    if (data.empty()) return;
    if (data[0] == kOptions) {
        if (from != kHostId || data.size() != 6) return;
        g_seconds = std::min(data[1] << 8 | data[2], kMostSeconds);
        g_extraSeconds = std::min(data[3] << 8 | data[4], kMostSeconds);
        g_extraEvery = std::max<int>(data[5], 1);
        ++g_changes;
    } else if (data[0] == kPause) {
        if (data.size() != 2 || !known) return;
        if (IsHost()) SetWant(from, data[1] != 0);
        else if (from == kHostId) g_wants = data[1] & ((1u << netplay::kMaxPlayers) - 1);
    } else if (data[0] == kPhrase) {
        if (data.size() != 2 || !QuickChat::Received(from, data[1])) Refuse(from);
    } else if (!OnlineWatch::Received(from, data, number)) {
        OnlineMatch::Received(from, data, number);
    }
}

// Nothing more from this player counts.
void Gone(uint8_t player, uint32_t number, bool extra) {
    g_going &= static_cast<uint8_t>(~(1u << player));
    if (!OnlineWatch::PlayerLeft(player, number, extra)) OnlineMatch::PlayerLeft(player, number, extra);
}

void TakeMail() {
    for (;;) {
        netplay::Delivery::Arrived one;
        {
            const Guard lock(g_lock);
            if (!g_mail.next(one)) return;
        }
        ++g_changes;
        if (one.gone) Gone(one.from, one.number, one.extra);
        else Arrived(one.from, one.message, one.number);
    }
}

// Whether the host tells everybody when somebody is gone. Whoever watches isn't told when a match begins.
bool HostTells() { return g_locked || IsWatching(); }

bool SomebodyIsAway() { return std::find(g_away.begin(), g_away.end(), true) != g_away.end(); }

// The connection has ended for good.
void Ends(std::string problem, const std::string& details = {}) {
    g_problem = std::move(problem);
    {
        const Guard lock(g_lock);
        g_client->leave();    // It could still know a way back.
        Clear();
    }
    RT_LOG(RT_TAG_RUNTIME) << "Online: " << g_problem << (details.empty() ? "" : " (" + details + ")") << std::endl;
    OnlineMatch::RoomLost();
}

void Happened(netplay::Event& event) {
    using Type = netplay::Event::Type;
    ++g_changes;
    const bool known = event.player < g_players.size();
    if (known && (event.type == Type::PlayerJoined || event.type == Type::Data)) g_heard[event.player] = Clock::now();
    switch (event.type) {
    case Type::RoomJoined:
        g_entered = Clock::now();
        g_asks = false;
        {
            const Guard lock(g_lock);
            g_place = {true, event.player, event.text};
            g_mail.begin(event.player);
        }
        if (!IsWatching()) NamePlayer(Self(), Name());
        OnlineWatch::RoomOpens();
        if (!g_testFile.empty() && IsHost()) std::ofstream(g_testFile) << Code() << std::endl;
        break;
    case Type::Features: {
        const Guard lock(g_lock);
        TellList();
        OnlineWatch::FeaturesKnown();
        break;
    }
    case Type::Listed: g_asked = false; break;
    case Type::PlayerJoined:
        if (!known) break;
        NamePlayer(event.player, event.text);
        {
            const Guard lock(g_lock);
            g_mail.joined(event.player);
        }
        if (IsHost()) SendOptions(event.player);
        break;
    case Type::PlayerLeft:
        if (!known) break;
        if (OnlineMatch::InMatch()) Tell(g_players[event.player] + " is no longer in the match. The computer plays on for them.");
        NamePlayer(event.player, "");
        SetWant(event.player, false);
        QuickChat::PlayerLeft(event.player);
        g_away[event.player] = false;
        // In a match everybody has to agree on what this player still did. The host says so, and what is missing comes
        // from there.
        if (HostTells()) {
            g_going |= static_cast<uint8_t>(1u << event.player);
            const Guard lock(g_lock);
            if (IsHost()) g_mail.gone(event.player);
        } else {
            {
                const Guard lock(g_lock);
                g_mail.left(event.player);
            }
            Gone(event.player, 0, false);
        }
        break;
    case Type::RoomLocked: g_locked = true; break;
    case Type::RoomUnlocked:
        g_locked = false;
        for (uint8_t player = 0; player < g_players.size(); ++player)    // The match was over on the host's side already.
            if ((g_going >> player & 1) != 0) Gone(player, 0, false);
        break;
    case Type::PlayerAway:
        if (!known) break;
        g_away[event.player] = true;
        RT_LOG(RT_TAG_RUNTIME) << "Online: player " << int(event.player) << " is away" << std::endl;
        break;
    case Type::PlayerBack: {
        if (!known) break;
        g_away[event.player] = false;
        g_heard[event.player] = Clock::now();
        if (OnlineMatch::InMatch()) Tell(g_players[event.player] + " is back.");
        const Guard lock(g_lock);
        g_mail.cameBack();
        break;
    }
    case Type::Returned: {
        const Guard lock(g_lock);
        g_way.Returned();
        g_place = {true, event.player, event.text};
        g_away.fill(false);
        g_heard.fill(Clock::now());
        g_mail.cameBack();
        if (!g_locked && IsHost()) g_unlockBy = Clock::now() + kUnlockAfter;    // The room is locked now, whatever it was before.
        else g_locked = true;
        if (g_banned) OnlineWatch::AskFirst();    // The server may have forgotten who.
        if (OnlineMatch::InMatch()) Tell("You are back in the match.");
        break;
    }
    case Type::Data:
        if (netplay::Delivery::owns(event.data)) {
            --g_changes;
            bool good = false;
            {
                const Guard lock(g_lock);
                good = g_mail.receive(event.player, event.data);
            }
            if (!good) Refuse(event.player);
        } else if (const uint8_t kind = event.data.empty() ? uint8_t{0} : event.data[0];
                   event.player == kHostId && (kind == kOptions || kind == kPause || kind == kWatchBegin || kind == kWatchPiece)) {
            Arrived(event.player, event.data, 0);    // for this player alone
        } else {
            Refuse(event.player);
        }
        break;
    case Type::WatcherJoined:
        OnlineWatch::Joined(event.player, Harmless(event.text));
        SendToWatcher(event.player, Options());
        SendToWatcher(event.player, {kPause, g_wants});
        break;
    case Type::WatcherAsks: OnlineWatch::Asked(event.player, Harmless(event.text)); break;
    case Type::WatchCode: OnlineWatch::OwnCode(event.text); break;
    case Type::WaitForHost:
        g_asks = true;
        OnlineWatch::Waits();
        break;
    case Type::WatcherLeft: OnlineWatch::Left(event.player); break;
    case Type::Closed: {
        if (event.error == netplay::ErrorCode::RoomIsLocked || event.error == netplay::ErrorCode::RoomFull) g_watchable = g_typed;
        if (!OnlineWatch::Active()) {
            const Guard lock(g_lock);
            const bool first = !g_way.Active();
            if (g_way.Lost(event.error, g_place.open && g_client->canComeBack(), g_place.id == kHostId, OnlineMatch::InMatch())) {
                if (first && IsHost()) OnlineWatch::LineLost();
                RT_LOG(RT_TAG_RUNTIME) << "Online: no connection to the room: " << FsOnline::Describe(event.error)
                                       << (event.text.empty() ? "" : " (" + event.text + ")") << std::endl;
                break;
            }
            event.error = g_way.Reason();
        }
        OnlineWatch::RoomClosed();
        if (const bool watching = OnlineWatch::Active(); OnlineWatch::Lost(event.error)) {
            RT_LOG(RT_TAG_RUNTIME) << "Online: lost the match: " << FsOnline::Describe(event.error) << std::endl;
            const Guard lock(g_lock);
            g_place = {};
            break;
        } else if (watching && OnlineMatch::InMatch()) {
            Tell(FsOnline::Describe(event.error) + " You can't watch any longer.", "Watching");
        }
        std::string problem = FsOnline::Describe(event.error);
        if (event.error == netplay::ErrorCode::DifferentGame && event.hostBuild != 0) {
            g_hostIsNewer = event.hostBuild > FsOnline::Build();
            problem = g_hostIsNewer ? "The host has a newer version of Suit Yourself than you."
                                      : "The host has an older version of Suit Yourself than you. You can play together once they update.";
        }
        Ends(problem, event.text);
        if (OnlineMatch::InMatch() && !OnlineWatch::WantsOut()) Tell(g_problem + " The computer plays on for the others.");
        break;
    }
    default: break;
    }
}

// FS_TEST_ONLINE is host:FILE, join:FILE or look:FILE, which watches. The host writes the room's code to the file.
void StartTest() {
    static const char* const test = std::getenv("FS_TEST_ONLINE");
    static bool host = false, watch = false, started = false;
    if (test == nullptr) return;
    // A test asks for a pause by writing 1 into memory that the game doesn't know of, and takes that back with a 2.
    constexpr uint32_t kTestPause = 0x81880004;
    if (const uint32_t wish = OnlineMatch::Playing() ? Memory::Read32(kTestPause) : 0; wish != 0) {
        Memory::Write32(kTestPause, 0);
        WantPause(wish == 1);
    }
    if (!started) {
        started = true;
        const std::string text = test;
        host = text.rfind("host:", 0) == 0;
        g_testFile = text.substr(5);
        watch = text.rfind("look:", 0) == 0;
        g_name = host ? "Host" : watch ? "Watcher" : "Guest";
        if (host) Host();
        if (const char* const seconds = std::getenv("FS_TEST_ONLINE_SECONDS"); host && seconds != nullptr) {
            SetMoveSeconds(std::atoi(seconds));
            // SECONDS,TURNS; without it none, so that a test of the limit doesn't wait for it.
            int extra = 0, every = 1;
            if (const char* const text = std::getenv("FS_TEST_ONLINE_EXTRA"); text != nullptr) std::sscanf(text, "%d,%d", &extra, &every);
            SetExtraTime(extra, every);
        }
    }
    if (host || g_testFile.empty()) return;
    std::string code;
    std::ifstream(g_testFile) >> code;
    if (code.empty()) return;
    g_testFile.clear();
    if (watch) Watch(code);
    else Join(code);
}
} // namespace

bool Available() { return !FsOnline::Server().empty(); }

void Host() {
    const Guard lock(g_lock);
    if (!Fresh().create(FsOnline::Connect(), Name(), FsOnline::Build())) g_problem = FsOnline::Describe(netplay::ErrorCode::CannotConnect);
}

void Join(const std::string& code) {
    const Guard lock(g_lock);
    g_typed = code;
    if (!Fresh().join(FsOnline::Connect(), code, Name(), FsOnline::Build())) g_problem = FsOnline::Describe(netplay::ErrorCode::NoSuchRoom);
}

void Watch(const std::string& code) {
    const Guard lock(g_lock);
    if (!Fresh().watch(FsOnline::Connect(), code, Name(), FsOnline::Build())) g_problem = FsOnline::Describe(netplay::ErrorCode::NoSuchRoom);
}
bool IsWatching() {
    const Guard lock(g_lock);
    return g_client && g_client->isWatching();
}
bool AsksToWatch() { return g_asks && Where() == State::Connecting; }
std::string TakeWatchable() { return std::exchange(g_watchable, {}); }
void WatchAgain(const std::string& code) {
    {
        const Guard lock(g_lock);
        if (g_client && g_client->canComeBack()) {
            Clear();
            g_asks = false;
            ++g_changes;
            if (g_client->comeBack()) return;
        }
    }
    Watch(code);
}
void JoinListed(const std::string& id) {
    const Guard lock(g_lock);
    g_typed.clear();
    if (!Fresh().joinListed(FsOnline::Connect(), id, Name(), FsOnline::Build())) g_problem = FsOnline::Describe(netplay::ErrorCode::NotListed);
}

void Leave(const std::string& why) {
    const Guard lock(g_lock);
    if (!g_client) return;
    if (OnlineWatch::Active()) OnlineWatch::Lost(netplay::ErrorCode::HostLeft);    // It isn't tried again.
    OnlineWatch::RoomClosed();
    g_client->leave();
    Clear();
    g_problem = why;
    ++g_changes;
    if (!why.empty()) RT_LOG(RT_TAG_RUNTIME) << "Online: " << why << std::endl;
    OnlineMatch::RoomLost();
    if (!why.empty() && OnlineMatch::InMatch()) Tell(OnlineWatch::WantsOut() ? why : why + " The computer plays on for the others.");
}

State Where() {
    const Guard lock(g_lock);
    if (g_way.Active()) return OnlineMatch::InMatch() ? State::Open : State::Connecting;
    if (g_place.open) return State::Open;
    return !g_client || !g_client->isBusy() ? State::None : State::Connecting;
}
bool IsHost() {
    const Guard lock(g_lock);
    return g_place.open && g_place.id == kHostId;
}
uint8_t Self() {
    const Guard lock(g_lock);
    return g_place.id;
}
std::string Code() {
    const Guard lock(g_lock);
    return g_place.code;
}
const std::array<std::string, netplay::kMaxPlayers>& Players() { return g_players; }
int PlayerCount() {
    return static_cast<int>(std::count_if(g_players.begin(), g_players.end(), [](const std::string& name) { return !name.empty(); }));
}
std::string TakeProblem() { return std::exchange(g_problem, {}); }
bool TakeHostIsNewer() { return std::exchange(g_hostIsNewer, false); }
uint32_t Changes() { return g_changes; }
void Changed() { ++g_changes; }
// The room's screens put names into the game's own texts, where these characters begin a command.
std::string Harmless(std::string name) {
    for (char& c : name)
        if (std::string_view("<>{}%\\").find(c) != std::string_view::npos) c = '-';
    return name;
}

std::string Name() {
    if (!g_name.empty()) return g_name;
    try {
        g_name = toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), "online", "name", std::string());
    } catch (const std::exception&) {
        // No settings yet, or a broken file, which other code reports.
    }
    if (g_name.empty()) g_name = "Player";
    return g_name;
}
void SetName(const std::string& name) {
    if (name.empty()) return;
    g_name = name;
    RuntimeConfigFile::WriteSetting("online", "name", RuntimeConfigFile::FormatString(name));
}

int MoveSeconds() { return g_seconds; }
void SetMoveSeconds(int seconds) {
    g_seconds = std::clamp(seconds, 0, kMostSeconds);
    ++g_changes;
    if (IsHost()) SendOptions(kEveryone);
}
int ExtraSeconds() { return g_extraSeconds; }
int ExtraEvery() { return g_extraEvery; }
void SetExtraTime(int seconds, int every) {
    g_extraSeconds = std::clamp(seconds, 0, kMostSeconds);
    g_extraEvery = std::clamp(every, 1, 255);
    ++g_changes;
    if (IsHost()) SendOptions(kEveryone);
}

void ShowInList(const std::optional<netplay::Listing>& listing) {
    const Guard lock(g_lock);
    g_listing = listing;
    ++g_changes;
    TellList();
}
InList Listed() {
    const Guard lock(g_lock);
    if (!g_listing) return InList::Private;
    if (!IsHost()) return InList::Asking;
    if (!HasList()) return Clock::now() - g_entered < kFeaturesTime ? InList::Asking : InList::Refused;
    if (!g_told) return InList::Refused;
    return g_asked ? InList::Asking : g_client->listState() == netplay::ListState::On ? InList::Yes : InList::Refused;
}
netplay::ListState WhyRefused() {
    const Guard lock(g_lock);
    return HasList() ? g_client->listState() : netplay::ListState::Off;
}

void WantPause(bool pause) {
    const uint8_t self = Self();
    if (self >= netplay::kMaxPlayers) return;
    SetWant(self, pause);
    if (!IsHost()) Send(kEveryone, {kPause, static_cast<uint8_t>(pause)});
}
bool WantsPause() { return Self() < netplay::kMaxPlayers && (g_wants >> Self() & 1) != 0; }
static bool PausedByPlayers() { return (g_wants >> kHostId & 1) != 0 || std::popcount(g_wants) * 2 > PlayerCount(); }
bool Paused() { return OnlineMatch::Playing() && (PausedByPlayers() || Waits()); }

bool Waits() {
    const Guard lock(g_lock);
    return g_way.Active() || (g_place.open && SomebodyIsAway());
}
bool CanStopWaiting() {
    const Guard lock(g_lock);
    return OnlineMatch::Playing() && Waits() && (g_way.Active() || IsHost() || g_away[kHostId]);
}
void StopWaiting() {
    if (!CanStopWaiting()) return;
    const Guard lock(g_lock);
    if (g_way.Active() || !IsHost()) {
        Leave();
        Tell("You have left the room. The computer plays on for the others.");
        return;
    }
    for (uint8_t player = 0; player < g_away.size(); ++player) if (g_away[player]) Remove(player);
}
static std::string WaitText() {
    const Guard lock(g_lock);
    if (!Waits()) return {};
    const std::string how = CanStopWaiting() ? " To play on without waiting, choose Stop waiting in the Game menu (F10)." : "";
    if (g_way.Active()) return "Your connection was lost. Trying to get back into the match..." + how;
    std::string who;
    for (std::size_t i = 0; i < g_away.size(); ++i)
        if (g_away[i]) who += (who.empty() ? "" : ", ") + g_players[i];
    return "Waiting for " + who + " to reconnect." + how;
}
std::string PauseText(bool untilPress) {
    if (!OnlineMatch::Playing() || g_wants == 0) return {};
    std::string who;
    for (std::size_t i = 0; i < g_players.size(); ++i)
        if ((g_wants >> i & 1) != 0) who += (who.empty() ? "" : ", ") + g_players[i];
    if (PausedByPlayers()) {
        return "Paused by " + who + ". " + (!WantsPause() ? "It goes on when they do."
                                            : untilPress  ? "Press any button of the game to go on."
                                                          : "To go on, choose Pause in the Game menu (F10) again.");
    }
    return who + " would like a pause." + (OnlineWatch::Active() ? "" : !WantsPause() ? " If you agree, choose Pause in the Game menu (F10)."
                                           : untilPress  ? " Your next button takes that back."
                                                         : "");
}

void Tell(std::string text, const char* tag) {
    RT_LOG(RT_TAG_RUNTIME) << "Online: on screen: " << text << std::endl;
    if (g_news.size() >= kMostNews) g_news.erase(g_news.begin());
    g_news.push_back({{tag, std::move(text)}, Clock::now() + kNewsTime});
}
std::vector<FsMatchLines::Line> News() {
    const Clock::time_point now = Clock::now();
    if (!OnlineMatch::Playing() && OnlineMatch::InMatch())    // the match is still loading
        for (Told& news : g_news) news.until = now + kNewsTime;
    std::erase_if(g_news, [&](const Told& news) { return news.until <= now; });
    std::vector<FsMatchLines::Line> all;
    if (std::string watching = OnlineWatch::Text(); !watching.empty()) all.push_back({"Watching", std::move(watching)});
    if (std::string waiting = OnlineMatch::Playing() ? WaitText() : std::string(); !waiting.empty()) all.push_back({"Online", std::move(waiting), FsMatchLines::kPause});
    for (const Told& news : g_news) all.push_back(news.line);
    return all;
}

void Send(uint8_t to, const Bytes& message) {
    const Guard lock(g_lock);
    if (!g_client) return;
    if (to != kEveryone) {
        g_client->send(to, message.data(), message.size());
        return;
    }
    if (!g_place.open) return;
    g_mail.send(message);
    SendMail();
}
bool Locked() { return g_locked; }
void MatchStarts() {
    const Guard lock(g_lock);
    g_mail.matchStarts();
}
netplay::Delivery::Numbers MailNumbers() {
    const Guard lock(g_lock);
    return g_mail.numbers();
}
bool MailStartsAt(const netplay::Delivery::Numbers& numbers) {
    const Guard lock(g_lock);
    return g_mail.startAt(numbers);
}
bool LacksMail() {
    const Guard lock(g_lock);
    return g_mail.lacks();
}
void SayPhrase(uint8_t phrase) { Send(kEveryone, {kPhrase, phrase}); }
void Refuse(uint8_t player) {
    const Guard lock(g_lock);
    RT_LOG(RT_TAG_RUNTIME) << "Online: player " << int(player) << " sent something that no game would" << std::endl;
    if (IsHost()) {
        g_client->removePlayer(player);
    } else if (player == kHostId) {
        Leave("The host sent something that this game can't use, so you left the room.");
    }
}
void Remove(uint8_t player) {
    const Guard lock(g_lock);
    if (IsHost()) g_client->removePlayer(player);
}
void Ban(uint8_t player) {
    const Guard lock(g_lock);
    if (!IsHost()) return;
    RT_LOG(RT_TAG_RUNTIME) << "Online: the host removes player " << int(player) << std::endl;
    g_banned = true;
    if (!g_client->banPlayer(player)) g_client->removePlayer(player);
}
bool CanBan() {
    const Guard lock(g_lock);
    return HasList();
}
void Lock(const std::string& board) {
    const Guard lock(g_lock);
    if (!IsHost()) return;
    g_locked = true;
    g_unlockBy.reset();
    g_client->lockRoom(board);
}
void Unlock() {
    const Guard lock(g_lock);
    if (!IsHost()) return;
    g_locked = false;
    if (g_way.Active()) return;    // when it is back
    g_client->unlockRoom();
}
bool CanBeWatched() {
    const Guard lock(g_lock);
    return IsHost() && (g_client->features() & netplay::kFeatureWatch) != 0;
}
void AllowWatchers(netplay::Watching who) {
    const Guard lock(g_lock);
    if (IsHost()) g_client->allowWatchers(who);
}
void LetWatcherIn(uint8_t watcher) {
    const Guard lock(g_lock);
    if (IsHost()) g_client->letWatcherIn(watcher);
}
void RemoveWatcher(uint8_t watcher) {
    const Guard lock(g_lock);
    if (IsHost()) g_client->removeWatcher(watcher);
}
void SendToWatcher(uint8_t watcher, const Bytes& message) {
    const Guard lock(g_lock);
    if (IsHost()) g_client->sendToWatcher(watcher, message.data(), message.size());
}

// The host removes players who are gone, and nobody can go on without the host.
void CheckSilence() {
    const Guard lock(g_lock);
    if (!g_client->inRoom()) return;
    // After standing still itself, as when the computer slept, this game can't blame the others.
    static Clock::time_point looked;
    if (Clock::now() - std::exchange(looked, Clock::now()) > kTellEvery) g_heard.fill(looked);
    for (uint8_t i = 0; i < g_heard.size(); ++i) {
        if (i == Self() || g_said[i].empty() || g_away[i] || Clock::now() - g_heard[i] < kLongestSilence) continue;
        if (IsHost()) {
            RT_LOG(RT_TAG_RUNTIME) << "Online: nothing heard from player " << int(i) << " for a minute" << std::endl;
            g_heard[i] = Clock::now();    // It takes a moment until the room says that they left.
            g_client->removePlayer(i);
        } else if (i == kHostId) {
            return Leave("The host's connection was lost.");
        }
    }
}

void EveryFrame() {
    StartTest();
    if (!g_client) return;
    for (;;) {
        netplay::Event event;
        {
            const Guard lock(g_lock);
            g_client->poll();
            if (!g_client->nextEvent(event)) break;
        }
        Happened(event);
        TakeMail();
    }
    {
        const Guard lock(g_lock);
        if (g_way.Due() && !g_client->comeBack()) Leave("The connection was lost.");
        if (g_unlockBy && g_client->inRoom() && (!SomebodyIsAway() || Clock::now() >= *g_unlockBy)) {
            g_unlockBy.reset();
            if (!g_locked) g_client->unlockRoom();
        }
        SendMail();
    }
    CheckSilence();
    OnlineWatch::EveryFrame();
}

} // namespace OnlineRoom
