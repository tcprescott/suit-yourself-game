// See fs_online_watch.h and recomp/docs/watching.md.
#include "fs_online_watch.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

#include <imgui.h>
#include <toml.hpp>

#include "fs_input.h"
#include "fs_online_catchup.h"
#include "fs_online_match.h"
#include "fs_online_return.h"
#include "fs_online_room.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace OnlineWatch {
namespace {
using Clock = std::chrono::steady_clock;
using std::chrono::seconds;
using netplay::Bytes;
using netplay::ErrorCode;
using netplay::kEveryone;
using netplay::kHostId;
using netplay::Watching;

// The first byte of messages between the games of a room, as in fs_online_room.cpp.
constexpr uint8_t kBegin = 105;     // from the host, to somebody who starts to watch: u32 bytes of the match so far, 0 without one; 4 u32: the
                                    // number of each player's first message that isn't in it (netplay/delivery.h)
constexpr uint8_t kPiece = 106;     // the next bytes of it
constexpr uint8_t kNames = 107;     // from the host, to everybody: who watches

// The relay closes a room whose host sends more than 256 KB in a second for long, so all who start to watch share half.
constexpr std::size_t kPieceSize = 16 * 1024;
constexpr double kBytesInASecond = 128 * 1024, kMostSaved = 64 * 1024;

// ---- the host ----

struct Stream {
    uint8_t to;
    Bytes data;
    std::size_t at = 0;
};
std::deque<Stream> g_streams;
double g_saved = kMostSaved;
Clock::time_point g_streamed;

std::mutex g_lock;    // for the next six
std::vector<Watcher> g_watchers, g_asking;
std::vector<uint8_t> g_away, g_in;
std::vector<std::string> g_sentAway;
std::string g_ownCode;
std::vector<std::pair<std::string, Clock::time_point>> g_known;    // whom the host has let in, and when they left or came
std::atomic<bool> g_possible{false};
std::atomic<int> g_refusals{0};         // of people who asked, in this room
std::atomic<int> g_allowed{-1};         // -1: not read yet
std::atomic<bool> g_allowedChanged{false}, g_stop{false};

// ---- whoever watches ----

enum class Stage { Nothing, Asked, Receiving, Live };
std::atomic<bool> g_active{false};
Stage g_stage = Stage::Nothing;
std::size_t g_size = 0;
Bytes g_match;
struct Held {
    uint8_t from;
    std::optional<Bytes> message;    // none: they left
    uint32_t number;
};
std::vector<Held> g_held;    // what came in before the match so far was complete
std::size_t g_heldBytes = 0;
constexpr std::size_t kMostHeld = 50'000, kMostHeldBytes = 8u << 20;
Clock::time_point g_since;              // the stage
constexpr auto kPatience = seconds(60);
bool g_out = false, g_next = false, g_waits = false;
int g_tries = 0;
constexpr int kMostTries = 5;
// After a lost connection. The host may have to come back first, and the players' seats wait for two minutes.
std::optional<Clock::time_point> g_lost;
int g_losses = 0;
constexpr int kMostLosses = 100;
constexpr auto kKeepTrying = seconds(300);
std::optional<Clock::time_point> g_lacking;    // since when something is known to be missing
constexpr auto kMostLacking = seconds(10);
netplay::Delivery::Numbers g_numbers{};        // where the messages begin that aren't in the match so far
Clock::time_point g_lastTry;
std::optional<Clock::time_point> g_again;    // when to ask for the match once more
std::string g_code;
Clock::time_point g_hintUntil;
constexpr auto kHint = seconds(10), kTwice = seconds(3);
std::optional<Clock::time_point> g_pressed;
uint32_t g_before = 0;

void Go(Stage stage) {
    g_waits = false;
    g_stage = stage;
    g_since = Clock::now();
}
void Forget() {
    g_match.clear();
    g_held.clear();
    g_heldBytes = 0;
}

// Leaves the match, and the room too if there is something wrong.
void Out(const std::string& why) {
    g_again.reset();
    Forget();
    Go(Stage::Nothing);
    g_out = OnlineMatch::InMatch();
    g_active = false;
    OnlineRoom::Leave(why);
}

void Again(std::chrono::milliseconds in) {
    Forget();
    Go(Stage::Nothing);
    g_again = Clock::now() + in;
}

bool Hold(Held held) {
    g_heldBytes += held.message ? held.message->size() : 0;
    if (g_held.size() >= kMostHeld || g_heldBytes > kMostHeldBytes) Out("Too much arrived before the match could be shown.");
    else g_held.push_back(std::move(held));
    return true;
}

void Complete() {
    std::string problem;
    switch (OnlineMatch::Follow(g_match, problem)) {
    case OnlineMatch::Followed::No: return Out(problem);
    case OnlineMatch::Followed::NotYet: return Again(seconds(5));
    case OnlineMatch::Followed::Yes: break;
    }
    RT_LOG(RT_TAG_RUNTIME) << "Online: got the match so far, " << g_match.size() << " bytes, and " << g_held.size() << " messages since" << std::endl;
}
void GoLive() {
    const auto held = std::exchange(g_held, {});
    Go(Stage::Live);
    g_lost.reset();
    g_lacking.reset();
    Forget();
    for (const Held& one : held) {
        if (!one.message) OnlineMatch::PlayerLeft(one.from, one.number, false);
        else if (one.number >= g_numbers[one.from]) OnlineMatch::Received(one.from, *one.message, one.number);
    }
}

void TellNames() {
    Bytes message{kNames};
    const auto names = Names();
    message.push_back(static_cast<uint8_t>(names.size()));
    for (const std::string& name : names) {
        message.push_back(static_cast<uint8_t>(name.size()));
        message.insert(message.end(), name.begin(), name.end());
    }
    OnlineRoom::Send(kEveryone, message);
}

// Once in a few minutes for each name, or somebody could fill the screen with it.
std::vector<std::pair<std::string, Clock::time_point>> g_announced;
bool Announce(const std::string& name) {
    constexpr std::size_t kMost = 32;
    std::erase_if(g_announced, [](const auto& one) { return Clock::now() - one.second > std::chrono::minutes(3); });
    if (g_announced.size() >= kMost || std::any_of(g_announced.begin(), g_announced.end(), [&](const auto& one) { return one.first == name; })) return false;
    g_announced.emplace_back(name, Clock::now());
    return true;
}

void News(const std::vector<Watcher>& now, const std::vector<Watcher>& before) {
    if (!OnlineMatch::InMatch() || g_active) return;
    for (const Watcher& one : now) {
        const auto same = [&](const Watcher& other) { return other.name == one.name; };
        if (std::count_if(now.begin(), now.end(), same) > std::count_if(before.begin(), before.end(), same) && Announce(one.name)) OnlineRoom::Tell(one.name + " is watching now.", "Watching");
    }
}

// A little to everybody who waits, one after the other.
void SendPieces() {
    const Clock::time_point now = Clock::now();
    g_saved = std::min(kMostSaved, g_saved + kBytesInASecond * std::chrono::duration<double>(now - g_streamed).count());
    g_streamed = now;
    while (!g_streams.empty()) {
        Stream stream = std::move(g_streams.front());
        const std::size_t size = std::min(kPieceSize, stream.data.size() - stream.at);
        if (g_saved < static_cast<double>(size)) {
            g_streams.front() = std::move(stream);
            return;
        }
        g_streams.pop_front();
        g_saved -= static_cast<double>(size);
        Bytes message{kPiece};
        message.insert(message.end(), stream.data.begin() + static_cast<std::ptrdiff_t>(stream.at), stream.data.begin() + static_cast<std::ptrdiff_t>(stream.at + size));
        OnlineRoom::SendToWatcher(stream.to, message);
        stream.at += size;
        if (stream.at < stream.data.size()) g_streams.push_back(std::move(stream));
    }
}

} // namespace

namespace {
constexpr std::array<const char*, 4> kSettings{"nobody", "code", "second code", "ask"};
}
Watching Allowed() {
    if (g_allowed < 0) {
        std::string who;
        try {
            who = toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), "online", "watching", std::string());
        } catch (const std::exception&) {
            // No settings yet, or a broken file, which other code reports.
        }
        const auto at = std::find(kSettings.begin(), kSettings.end(), who);
        g_allowed = at == kSettings.end() ? static_cast<int>(Watching::RoomCode) : static_cast<int>(at - kSettings.begin());
    }
    return static_cast<Watching>(g_allowed.load());
}
void Allow(Watching who) {
    g_allowed = static_cast<int>(who);
    g_allowedChanged = true;
    RuntimeConfigFile::WriteSetting("online", "watching", RuntimeConfigFile::FormatString(kSettings[static_cast<std::size_t>(who)]));
}
std::string Describe(Watching who) {
    constexpr std::array<const char*, 4> kNames{"nobody", "anyone with the code", "a second code", "ask me each time"};
    return kNames[static_cast<std::size_t>(who)];
}
std::string OwnCode() {
    const std::lock_guard lock(g_lock);
    return g_ownCode;
}
bool Possible() { return g_possible; }
// The answer may come after they left and another one got their number, so the name has to be the same too.
void SendAway(const Watcher& who) {
    const std::lock_guard lock(g_lock);
    const auto same = [&](const Watcher& one) { return one.number == who.number && one.name == who.name; };
    if (std::erase_if(g_asking, same) != 0) ++g_refusals;
    else if (std::none_of(g_watchers.begin(), g_watchers.end(), same)) return;
    // With a code they could come straight back.
    else if (Allowed() != Watching::Ask) {
        g_allowed = static_cast<int>(Watching::Ask);
        g_allowedChanged = true;
    }
    g_away.push_back(who.number);
}
bool Insists() { return g_refusals >= 3; }
std::vector<Watcher> Asking() {
    const std::lock_guard lock(g_lock);
    return g_asking;
}
void LetIn(const Watcher& who) {
    const std::lock_guard lock(g_lock);
    if (std::erase_if(g_asking, [&](const Watcher& one) { return one.number == who.number && one.name == who.name; }) != 0) g_in.push_back(who.number);
}

std::vector<Watcher> Watchers() {
    const std::lock_guard lock(g_lock);
    return g_watchers;
}
std::vector<std::string> Names() {
    std::vector<std::string> names;
    for (const Watcher& one : Watchers()) names.push_back(one.name);
    return names;
}
std::string NameList() {
    std::string all;
    for (const std::string& name : Names()) all += (all.empty() ? "" : ", ") + name;
    return all;
}

bool Active() { return g_active; }
void Stop() { g_stop = true; }

std::string Question() {
    const auto asking = Asking();
    return asking.empty() ? std::string() : asking.front().name + " would like to watch. To answer, choose Watching in the Game menu (F10).";
}

std::string Text() {
    if (!g_active && OnlineMatch::Playing()) return Question();
    if (!g_active || !OnlineMatch::Playing()) return {};
    if (StandsStill()) return g_waits ? "Waiting for the host to let you in again." : "The connection to the match was lost. Trying again...";
    if (g_pressed) return "Press it once more to stop watching.";
    if (Clock::now() >= g_hintUntil) return {};
    const FsInput::Hint hint = FsInput::HintFor(FsInput::kB);
    const std::string key = !hint.pad.empty() ? hint.pad : hint.key == "Escape" ? "Esc" : hint.key;
    return key.empty() ? "You are watching. To stop, choose Watching in the Game menu (F10)." : "You are watching. Press " + key + " twice to stop.";
}

void DrawWindow() {
    if (g_active) {
        ImGui::TextUnformatted("You are watching a match of others.");
        if (ImGui::Button("Stop watching")) Stop();
        return;
    }
    if (OnlineRoom::IsHost() ? Possible() : OnlineRoom::Where() == OnlineRoom::State::None) {
        ImGui::TextUnformatted("Who may watch my rooms");
        for (const Watching who : {Watching::RoomCode, Watching::Ask, Watching::OwnCode, Watching::Nobody}) {
            std::string label = Describe(who);
            label[0] = static_cast<char>(label[0] - 'a' + 'A');
            if (ImGui::RadioButton(label.c_str(), Allowed() == who)) Allow(who);
            if (const std::string code = OwnCode(); who == Watching::OwnCode && Allowed() == who && !code.empty()) {
                ImGui::SameLine();
                if (ImGui::Button(("Copy " + code).c_str())) FsInput::CopyText(code);
            }
        }
        ImGui::Spacing();
    }
    for (const Watcher& one : Asking()) {
        ImGui::PushID(one.number);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted((one.name + " would like to watch.").c_str());
        ImGui::SameLine();
        if (ImGui::Button("Let them in")) LetIn(one);
        ImGui::SameLine();
        if (ImGui::Button("No")) SendAway(one);
        ImGui::PopID();
    }
    const auto watchers = Watchers();
    if (watchers.empty()) {
        ImGui::TextUnformatted("Nobody is watching now.");
        return;
    }
    const bool host = OnlineRoom::IsHost();
    for (const Watcher& one : watchers) {
        ImGui::PushID(100 + one.number);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(one.name.c_str());
        if (host) {
            ImGui::SameLine();
            if (ImGui::Button("Send away")) SendAway(one);
        }
        ImGui::PopID();
    }
}

void RoomClosed() {
    g_possible = false;
    g_refusals = 0;
    g_allowed = -1;    // as the settings say; it may have changed for this room only
    g_streams.clear();
    g_announced.clear();
    const std::lock_guard lock(g_lock);
    g_watchers.clear();
    g_asking.clear();
    g_away.clear();
    g_in.clear();
    g_known.clear();
    g_sentAway.clear();
    g_ownCode.clear();
}

void RoomOpens() {
    RoomClosed();
    g_active = OnlineRoom::IsWatching();
    if (!g_active) return;
    g_code = OnlineRoom::Code();
    g_again.reset();
    Forget();
    Go(Stage::Asked);
}

void FeaturesKnown() {
    g_possible = OnlineRoom::CanBeWatched();
    if (g_possible) OnlineRoom::AllowWatchers(Allowed());
}
void OwnCode(const std::string& code) {
    const std::lock_guard lock(g_lock);
    g_ownCode = code;
}
void LineLost() {
    g_streams.clear();
    {
        const std::lock_guard lock(g_lock);
        for (const Watcher& one : g_watchers) g_known.emplace_back(one.name, Clock::now());
        while (g_known.size() > 16) g_known.erase(g_known.begin());
        g_watchers.clear();
        g_asking.clear();
        g_away.clear();
        g_in.clear();
    }
    TellNames();    // They hear it when the host is back.
}
void AskFirst() {
    if (Allowed() == Watching::Nobody || Allowed() == Watching::Ask) return;
    g_allowed = static_cast<int>(Watching::Ask);
    g_allowedChanged = true;
}
void Waits() { g_waits = true; }

void Asked(uint8_t watcher, const std::string& name) {
    const std::lock_guard lock(g_lock);
    // Whoever lost the connection, or has to begin again, needn't ask again. A name proves nothing, but whoever guesses
    // it can only watch.
    const auto known = std::find_if(g_known.begin(), g_known.end(), [&](const auto& one) { return one.first == name; });
    if (known != g_known.end() && Clock::now() - known->second < std::chrono::minutes(3)) {
        g_known.erase(known);
        g_in.push_back(watcher);
        return;
    }
    g_asking.push_back({watcher, name});
}

void Joined(uint8_t watcher, const std::string& name) {
    const auto before = Watchers();
    {
        const std::lock_guard lock(g_lock);
        std::erase_if(g_asking, [&](const Watcher& one) { return one.number == watcher; });
        g_watchers.push_back({watcher, name});
    }
    // What the match is now goes together with this event: later messages reach them by themselves.
    Stream stream{watcher, OnlineMatch::ForWatcher()};
    if (stream.data.size() > OnlineMatch::kMostCatchUp) stream.data.clear();
    const auto size = static_cast<uint32_t>(stream.data.size());
    Bytes begin{kBegin};
    const auto put = [&](uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) begin.push_back(static_cast<uint8_t>(value >> shift));
    };
    put(size);
    for (const uint32_t number : OnlineRoom::MailNumbers()) put(number);
    OnlineRoom::SendToWatcher(watcher, begin);
    std::erase_if(g_streams, [&](const Stream& other) { return other.to == watcher; });
    if (size != 0) g_streams.push_back(std::move(stream));
    TellNames();
    News(Watchers(), before);
}

void Left(uint8_t watcher) {
    std::erase_if(g_streams, [&](const Stream& other) { return other.to == watcher; });
    {
        const std::lock_guard lock(g_lock);
        std::erase_if(g_asking, [&](const Watcher& one) { return one.number == watcher; });
        const auto one = std::find_if(g_watchers.begin(), g_watchers.end(), [&](const Watcher& each) { return each.number == watcher; });
        if (one == g_watchers.end()) return;
        if (std::erase(g_sentAway, one->name) == 0) g_known.emplace_back(one->name, Clock::now());
        if (g_known.size() > 16) g_known.erase(g_known.begin());
        g_watchers.erase(one);
    }
    TellNames();
}

bool Lost(ErrorCode error) {
    const bool wasActive = g_active;
    if (!wasActive) return false;
    // Everything else is an answer that asking again won't change.
    if (OnlineReturn::Passes(error) && OnlineMatch::InMatch()) {
        const auto now = Clock::now();
        if (!g_lost) g_lost = now;
        if (now - g_lastTry > std::chrono::minutes(10)) g_losses = 0;
        if (now - *g_lost < kKeepTrying && ++g_losses < kMostLosses) {
            OnlineMatch::RoomLost();    // so that an arcade game can end
            Again(seconds(error == ErrorCode::TooManyTries ? 15 : now - *g_lost < seconds(1) ? 1 : 4));
            return true;
        }
    }
    g_lost.reset();
    g_losses = 0;
    g_out = OnlineMatch::InMatch();
    g_active = false;
    g_again.reset();
    Forget();
    Go(Stage::Nothing);
    return false;
}

bool Received(uint8_t from, const Bytes& message, uint32_t number) {
    const uint8_t kind = message[0];
    if (kind == kNames && from == kHostId) {
        netplay::Reader in(message.data() + 1, message.size() - 1);
        std::vector<Watcher> now;
        const uint8_t count = in.u8();
        for (uint8_t i = 0; i < count && i < netplay::kMaxWatchers && in.ok(); ++i) {
            now.push_back({0, in.str()});
            if (!netplay::isValidName(now.back().name)) return true;
            now.back().name = OnlineRoom::Harmless(std::move(now.back().name));
        }
        if (!in.done()) return true;
        const auto before = Watchers();
        {
            const std::lock_guard lock(g_lock);
            g_watchers = now;
        }
        OnlineRoom::Changed();
        News(now, before);
        return true;
    }
    if (kind == kNames || kind == kBegin || kind == kPiece) {
        if (!g_active || from != kHostId) return true;
        if (kind == kBegin && g_stage == Stage::Asked && message.size() == 5 + 4 * g_numbers.size()) {
            netplay::Reader in(message.data() + 5, message.size() - 5);
            for (uint32_t& first : g_numbers) first = in.u32();
            if (!OnlineRoom::MailStartsAt(g_numbers)) {    // The host is still getting it, after the server has started again.
                Again(seconds(1));
                return true;
            }
            g_size = static_cast<std::size_t>(message[1]) << 24 | static_cast<std::size_t>(message[2]) << 16 | static_cast<std::size_t>(message[3]) << 8 | message[4];
            if (g_size > OnlineMatch::kMostCatchUp) Out("The host sent something that this game can't use.");
            else if (g_size != 0) Go(Stage::Receiving);
            else {
                g_out = OnlineMatch::InMatch();    // it was over before the connection came back
                GoLive();
            }
        } else if (kind == kPiece && g_stage == Stage::Receiving) {
            if (g_match.size() + message.size() - 1 > g_size) {
                Out("The host sent something that this game can't use.");
                return true;
            }
            g_match.insert(g_match.end(), message.begin() + 1, message.end());
            g_since = Clock::now();
            if (g_match.size() < g_size) return true;
            Complete();
            if (g_active && !g_again) GoLive();
        }
        return true;
    }
    if (!g_active || g_stage == Stage::Live) return false;
    return from >= g_numbers.size() || Hold({from, message, number});
}

bool PlayerLeft(uint8_t player, uint32_t number, bool) { return g_active && g_stage != Stage::Live && Hold({player, {}, number}); }

void EveryFrame() {
    if (g_stop.exchange(false) && g_active) return Out({});
    if (g_allowedChanged.exchange(false) && g_possible) OnlineRoom::AllowWatchers(Allowed());
    std::vector<uint8_t> away, in;
    {
        const std::lock_guard lock(g_lock);
        away.swap(g_away);
        in.swap(g_in);
        for (const uint8_t watcher : away) {
            for (const Watcher& one : g_watchers) if (one.number == watcher) g_sentAway.push_back(one.name);
        }
        // Nobody has to answer any longer.
        if (Allowed() == Watching::RoomCode) for (const Watcher& one : g_asking) in.push_back(one.number);
        for (const uint8_t watcher : in) std::erase_if(g_asking, [&](const Watcher& one) { return one.number == watcher; });
        for (const uint8_t watcher : away) std::erase_if(g_asking, [&](const Watcher& one) { return one.number == watcher; });
    }
    for (const uint8_t watcher : away) OnlineRoom::RemoveWatcher(watcher);
    for (const uint8_t watcher : in) OnlineRoom::LetWatcherIn(watcher);
    SendPieces();
    if (!g_active) return;
    if (!OnlineMatch::Begun()) g_hintUntil = Clock::now() + kHint;    // from the first turn that they see
    if (!g_waits && (g_stage == Stage::Asked || g_stage == Stage::Receiving) && Clock::now() - g_since > kPatience) return Out("The match didn't arrive.");
    if (g_stage != Stage::Live || !OnlineRoom::LacksMail()) g_lacking.reset();
    else if (!g_lacking) g_lacking = Clock::now();
    else if (Clock::now() - *g_lacking > kMostLacking) OutOfStep();
    if (g_again && Clock::now() >= *g_again && OnlineMatch::CanFollow()) {
        g_again.reset();
        if (!g_lost) ++g_tries;
        g_lastTry = Clock::now();
        RT_LOG(RT_TAG_RUNTIME) << "Online: asking for the match again, " << (g_lost ? g_losses : g_tries) << std::endl;
        Go(Stage::Asked);
        if (g_lost) OnlineRoom::WatchAgain(g_code);
        else OnlineRoom::Watch(g_code);
    }
}

void OutOfStep() {
    if (!g_active || g_stage != Stage::Live) return;
    if (Clock::now() - g_lastTry > std::chrono::minutes(10)) g_tries = 0;
    if (g_tries >= kMostTries) return Out("This game could not stay in step with the match.");
    Again(std::chrono::milliseconds(0));
}
void NextMatch() { g_next = true; }
bool StandsStill() { return g_active && g_stage != Stage::Live; }
bool WantsOut() { return g_out; }
void MatchEnding() {
    g_out = false;
    if (std::exchange(g_next, false) && g_active) Again(std::chrono::milliseconds(0));
}

void NoteButtons(uint32_t held) {
    const uint32_t fresh = held & ~std::exchange(g_before, held);
    if (!g_active || !OnlineMatch::Playing()) {
        g_pressed.reset();
        return;
    }
    if (g_pressed && Clock::now() - *g_pressed > kTwice) g_pressed.reset();
    if ((fresh & FsInput::kB) != 0) {
        if (g_pressed) Stop();
        else g_pressed = Clock::now();
    }
}

} // namespace OnlineWatch
