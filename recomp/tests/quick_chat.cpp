// quick_chat: the ready-made phrases of an online room without the game: saying, muting, the limit, and what a changed
// game could send. It runs the game's own code (hle/fs_quick_chat.cpp, fs_online_room.cpp) against a room server on this
// computer, and draws two pictures. Built and run by quick_chat.sh.
//   quick_chat FOLDER     where the pictures go
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <SDL3/SDL_events.h>

#include <chrono>
#include <deque>
#include <memory>
#include <stdexcept>

#include "fs_game_hold.h"
#include "fs_online.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_quick_chat.h"
#include "netplay/delivery.h"
#include "netplay/server.h"
#include "no_memory.h"
#include "no_watchers.h"

// ---- what the game has for these ----

namespace {
uint16_t g_port = 0;
std::string g_said;
}
namespace FsGameMenu {
void Say(std::string text, std::function<void()> then) { g_said += text + "\n--\n"; if (then) then(); }
void Ask(std::string text, std::function<void(bool)> then) { g_said += text + "\n--\n"; then(true); }
void Refresh() {}
std::string Words(const char* english, const char*, const char*) { return english; }
} // namespace FsGameMenu
namespace OnlineMatch {
void Received(uint8_t, const netplay::Bytes&, uint32_t) {}
void PlayerLeft(uint8_t, uint32_t, bool) {}
void RoomLost() {}
bool Playing() { return false; }
bool InMatch() { return false; }
int PlayerOf(int) { return -1; }
} // namespace OnlineMatch
namespace GameHold { bool Covered() { return false; } }
namespace FsOnline {
std::string Server() { return "ws://127.0.0.1:" + std::to_string(g_port); }
std::string Connect() { return Server(); }
uint32_t Build() { return 7; }
netplay::ClientConfig ClientSettings() { return {}; }
std::string Describe(netplay::ErrorCode error) { return netplay::describe(error); }
} // namespace FsOnline
// Without the disc there is no font of the game, so the plates use the menus'.
extern "C" ImTextureID aurora_imgui_add_texture(uint32_t, uint32_t, const void*) { return 0; }
namespace aurora::window {
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept {
    left = top = 0; width = height = 1;
    return true;
}
} // namespace aurora::window

// ---- the test ----

namespace {
#undef CHECK
#define CHECK(what) do { if (!(what)) throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #what); } while (false)
using netplay::Event;
constexpr uint8_t kPhrase = 108;    // as in fs_online_room.cpp

struct Peer {    // somebody else's game
    netplay::Client client;
    netplay::Delivery mail;    // which carries what the players of a room tell each other
    std::vector<int> phrases;
    bool closed = false;
    void poll() {
        client.poll();
        for (Event e; client.nextEvent(e);) {
            if (e.type == Event::Type::RoomJoined) mail.begin(e.player);
            if (e.type == Event::Type::PlayerJoined) mail.joined(e.player);
            if (e.type == Event::Type::PlayerLeft) mail.left(e.player);
            if (e.type == Event::Type::Data && mail.owns(e.data)) CHECK(mail.receive(e.player, e.data));
            if (e.type == Event::Type::Closed) closed = true;
        }
        for (netplay::Delivery::Arrived one; mail.next(one);)
            if (!one.gone && one.message.size() == 2 && one.message[0] == kPhrase) phrases.push_back(one.message[1]);
        mail.poll([this](uint8_t to, const netplay::Bytes& message) { return client.inRoom() && client.send(to, message.data(), message.size()); });
    }
    void say(netplay::Bytes bytes) { bytes.insert(bytes.begin(), kPhrase); mail.send(std::move(bytes)); }
};
std::unique_ptr<netplay::Server> g_server;
std::deque<Peer> g_peers;

void Frame() {
    g_server->poll(0);
    for (Peer& peer : g_peers) peer.poll();
    OnlineRoom::EveryFrame();
}
template <class Until> bool Wait(Until until, int ms = 5000) {
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); std::chrono::steady_clock::now() < end;) {
        Frame();
        if (until()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
void Settle(int ms = 100) { Wait([] { return false; }, ms); }
Peer& Join(const std::string& name) {
    const int before = OnlineRoom::PlayerCount();
    Peer& peer = g_peers.emplace_back();
    CHECK(peer.client.join(FsOnline::Server(), OnlineRoom::Code(), name, FsOnline::Build()));
    CHECK(Wait([&] { return OnlineRoom::PlayerCount() == before + 1; }));
    return peer;
}

bool Key(SDL_Scancode code, bool letters = false, SDL_Keymod mod = SDL_KMOD_NONE) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.mod = mod;
    return QuickChat::HandleEvent(event, letters);
}
bool Has(const std::string& label) { return std::ranges::any_of(QuickChat::ScreenButtons(), [&](const auto& b) { return b.label == label; }); }
void Choose(const std::string& label) {
    for (const auto& button : QuickChat::ScreenButtons())
        if (button.label == label) return button.chosen();
    throw std::runtime_error("no button " + label);
}

void Test(Runner& runner, const std::string& folder) {
    // How many phrases are on the screen, by what is drawn behind everything.
    const auto drawn = [&] { runner.takeFonts(); runner.frame(2); return ImGui::GetDrawData()->TotalVtxCount; };
    CHECK(!QuickChat::Ready() && !Key(SDL_SCANCODE_T) && !QuickChat::Say(0));
    OnlineRoom::Host();
    CHECK(Wait([] { return QuickChat::Ready(); }));
    Peer& lena = Join("Lena");
    const int empty = drawn();

    CHECK(!Key(SDL_SCANCODE_1) && !Key(SDL_SCANCODE_T, true) && !Key(SDL_SCANCODE_T, false, SDL_KMOD_CTRL));
    CHECK(Key(SDL_SCANCODE_T) && !Key(SDL_SCANCODE_A));    // the game keeps its keys
    drawn();
    CHECK(runner.shot(folder + "/list.ppm"));
    CHECK(Key(SDL_SCANCODE_3) && !Key(SDL_SCANCODE_3));    // saying something closes the list
    CHECK(Key(SDL_SCANCODE_T) && Key(SDL_SCANCODE_KP_0));
    CHECK(Key(SDL_SCANCODE_T) && Key(SDL_SCANCODE_ESCAPE) && !Key(SDL_SCANCODE_ESCAPE));
    CHECK(Wait([&] { return lena.phrases == std::vector<int>{2, 9}; }));
    lena.say({1});
    Settle();
    CHECK(drawn() > empty && runner.shot(folder + "/lines.ppm"));

    // No more than three at once, and then one in three seconds.
    Choose("Thanks!");
    CHECK(g_said.empty());
    Choose("Thanks!");
    CHECK(!g_said.empty());
    Settle(3200);
    CHECK(QuickChat::Say(0) && !QuickChat::Say(0));

    // A changed game that floods the room is only shown as often as an honest one, and stays.
    QuickChat::Forget();
    for (int i = 0; i < 50; ++i) lena.say({4});
    Settle();
    const int flood = drawn();
    QuickChat::Forget();
    for (int i = 0; i < 3; ++i) lena.say({4});
    Settle();
    CHECK(drawn() == flood && !lena.closed);

    // Muting is for the one in the room now, not for whoever gets that number next.
    QuickChat::Forget();
    Choose("Mute Lena");
    CHECK(Has("Unmute Lena"));
    lena.say({5});
    Settle();
    CHECK(drawn() == empty);
    lena.client.leave();
    CHECK(Wait([] { return OnlineRoom::PlayerCount() == 1; }));
    Peer& marco = Join("M##a%s%n");
    CHECK(Has("Mute M##a-s-n"));
    marco.say({6});
    Settle();
    CHECK(drawn() > empty && Key(SDL_SCANCODE_T));
    drawn();
    CHECK(Key(SDL_SCANCODE_T));

    // Anything but the number of a phrase sends its sender away, and so does a phrase that isn't numbered as mail.
    CHECK(!marco.closed);
    for (const netplay::Bytes& bad : std::vector<netplay::Bytes>{{10}, {255}, {}, {1, 2}, netplay::Bytes(500, 'a')}) {
        Peer& mallory = Join("Mallory");
        mallory.say(bad);
        CHECK(Wait([&] { return mallory.closed; }));
        CHECK(Wait([] { return OnlineRoom::PlayerCount() == 2; }));
    }
    Peer& mallory = Join("Mallory");
    const netplay::Bytes bare{kPhrase, 1};
    mallory.client.send(netplay::kEveryone, bare.data(), bare.size());
    CHECK(Wait([&] { return mallory.closed; }));
    OnlineRoom::Leave();
    CHECK(!QuickChat::Ready() && drawn() == empty && Has("The room is closed"));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        Runner runner(1280, 960, 1.0f);
        runner.under = [] { QuickChat::Draw(); };
        netplay::ServerConfig config;
        config.bindAddress = "127.0.0.1";
        g_server = std::make_unique<netplay::Server>(config);
        if (const std::string problem = g_server->start(); !problem.empty()) throw std::runtime_error(problem);
        g_port = g_server->port();
        Test(runner, argv[1]);
        std::printf("quick chat: passed\n");
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        std::fflush(stdout);
        std::_Exit(1);
    }
}
