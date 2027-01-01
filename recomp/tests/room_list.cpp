// room_list: the screens for public rooms without the game: "Make a room", "Find a room", the lobby and the list of
// players. It runs the game's own code for them (hle/fs_online_*.cpp, fs_room_browser.cpp) against a room server on this
// computer, with a small stand-in for the game's menus. Built and run by room_list.sh.
//   room_list PICTURE.ppm     tests, and draws the room browser
#define main MenuShotMain
#include "menu_shot.cpp"
#undef main

#include <array>
#include <chrono>
#include <deque>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include <SDL3/SDL_video.h>

#include "custom_boards.h"
#include "fs_input.h"
#include "fs_invitation.h"
#include "fs_list_panel.h"
#include "fs_mods.h"
#include "fs_online.h"
#include "fs_online_listing.h"
#include "fs_online_match.h"
#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_party_join.h"
#include "fs_own_screens.h"
#include "fs_picture_text.h"
#include "fs_privacy.h"
#include "fs_room_browser.h"
#include "matchsetup/setup.h"
#include "netplay/server.h"

#include "menu_rows.h"
#include "no_memory.h"
#include "no_watchers.h"

// ---- what the game has for these ----

namespace {
const FsGameMenu::Screen* g_screen = nullptr;
const FsGameMenu::Screen* g_next = nullptr;
std::string g_said;
uint16_t g_port = 0;
float g_wide = 1;    // how much of the window's width the picture has
FsInput::Pointer g_pointer;
bool g_click = false;
std::vector<FsMods::Listed> g_mods;
bool g_yes = true;            // the answer to every question
bool g_otherServer = false;
std::string g_copied;
const FsGameMenu::Screen* g_invited = nullptr;    // what the main menu goes to
}

namespace FsGameMenu {
void Open(const Screen& screen) { g_next = &screen; }
void BackTo(const Screen& screen) { g_next = &screen; }
void Back() { g_next = g_screen->parent; }
void Leave(uint32_t, bool) { g_said = "left"; }
void Say(std::string text, std::function<void()> then) { g_said = std::move(text); if (then) then(); }
void Ask(std::string text, std::function<void(bool)> then) { g_said = std::move(text); then(g_yes); }
void OpenFromMainMenu(const Screen* screen) { g_invited = screen; }
void Refresh() {}
bool Speaks() { return false; }
std::string Words(const char* english, const char*, const char*) { return english; }
} // namespace FsGameMenu
namespace FsInput {
Pointer GetPointer() { return g_pointer; }
bool TakeClick() { return std::exchange(g_click, false); }
void WheelPresses(uint32_t, uint32_t) {}
void CopyText(const std::string& text) { g_copied = text; }
} // namespace FsInput
namespace OnlineMatch {
void Received(uint8_t, const netplay::Bytes&, uint32_t) {}
void PlayerLeft(uint8_t, uint32_t, bool) {}
void RoomLost() {}
bool Playing() { return false; }
bool InMatch() { return false; }
int PlayerOf(int) { return -1; }
} // namespace OnlineMatch
namespace FsOnline {
std::string Server() { return "ws://127.0.0.1:" + std::to_string(g_port); }
std::string Connect() { return Server(); }
uint32_t Build() { return 7; }
bool IsOurs() { return !g_otherServer; }
bool OnTestServer() { return false; }
void Choose(Place place, const std::string&) { g_otherServer = place != Place::Ours; }
netplay::ClientConfig ClientSettings() { return {}; }
std::string Describe(netplay::ErrorCode error) { return netplay::describe(error); }
} // namespace FsOnline
namespace FsServerScreen {
std::string Name() { return "Suit Yourself"; }
std::string Help() { return {}; }
const FsGameMenu::Screen& Choice() { return OnlineMenu::Main(); }
} // namespace FsServerScreen
namespace FsOwnScreens {
void OfferUpdate(const std::string& text, std::function<void()> then) { FsGameMenu::Say(text, std::move(then)); }
const FsGameMenu::Screen& Mods() {
    static const FsGameMenu::Screen screen{.title = [] { return std::string("Mods"); }, .buttons = [] { return std::vector<FsGameMenu::Button>{}; }};
    return screen;
}
} // namespace FsOwnScreens
namespace FsPrivacy {    // everybody accepts at once
bool g_accepted = false;
std::function<void(bool)> g_then;
bool Accepted() { return g_accepted; }
const FsGameMenu::Screen& Question(std::function<void(bool)> then, bool) {
    static const FsGameMenu::Screen screen{.title = [] { return std::string("Online agreement"); }, .buttons = [] { return std::vector<FsGameMenu::Button>{}; },
                                           .each = [] { g_accepted = true; if (const auto next = std::exchange(g_then, {})) next(true); }};
    g_then = std::move(then);
    return screen;
}
} // namespace FsPrivacy
namespace FsModMemory { bool InMatch() { return false; } }
namespace FsPartyJoin { bool IsOpen() { return false; } }
namespace FsListPanel {    // a button for each line of each tab
FsGameMenu::Screen MakeScreen(const List& list, FsGameMenu::Screen like) {
    like.buttons = [&list] {
        std::vector<FsGameMenu::Button> all;
        const size_t tabs = list.tabs ? list.tabs().size() : 1;
        for (size_t tab = 0; tab < tabs; ++tab)
            for (const Entry& entry : list.entries(static_cast<int>(tab))) all.push_back({entry.name, "", entry.actions.empty() ? nullptr : entry.actions[0].run});
        return all;
    };
    return like;
}
} // namespace FsListPanel
namespace GameHold { bool Covered() { return false; } }
namespace FsMods { std::vector<Listed> List() { return g_mods; } }
namespace CustomBoards { std::vector<Choice> Choices() { return {{100, "Sky\nHarbour", false}}; } }
namespace matchsetup {
const std::vector<std::string>& boardNames() {
    static const std::vector<std::string> names{"Castle Trodain", "Yoshi's Island"};
    return names;
}
} // namespace matchsetup
extern "C" ImTextureID aurora_imgui_add_texture(uint32_t, uint32_t, const void*) { return 0; }
// There is no window here.
SDL_WindowFlags SDL_GetWindowFlags(SDL_Window*) { return 0; }
bool SDL_RestoreWindow(SDL_Window*) { return true; }
bool SDL_RaiseWindow(SDL_Window*) { return true; }
namespace aurora::window {
SDL_Window* get_sdl_window() { return nullptr; }
bool get_picture_area(float& left, float& top, float& width, float& height) noexcept {
    left = (1 - g_wide) / 2; top = 0; width = g_wide; height = 1;
    return true;
}
} // namespace aurora::window

// ---- the test ----

namespace {
#define CHECK(what) do { if (!(what)) throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #what); } while (false)

struct Peer {    // somebody else's game
    netplay::Client client;
    int joined = 0;
    netplay::ErrorCode closed = netplay::ErrorCode::None;
    static netplay::ClientConfig config() { netplay::ClientConfig c; c.features = netplay::kFeatureList; return c; }
    Peer() : client(config()) {}
    void poll() {
        client.poll();
        for (netplay::Event e; client.nextEvent(e);) {
            if (e.type == netplay::Event::Type::Closed) closed = e.error;
            if (e.type == netplay::Event::Type::PlayerJoined) ++joined;
        }
    }
};
std::unique_ptr<netplay::Server> g_server;
std::deque<Peer> g_peers;

void Frame(uint32_t held = 0) {
    if (g_server) g_server->poll(0);
    for (Peer& peer : g_peers) peer.poll();
    OnlineRoom::EveryFrame();
    uint32_t hold = held, other = 0;
    FsRoomBrowser::TakeButtons(hold, other);
    if (g_next != nullptr) {
        g_screen = std::exchange(g_next, nullptr);
        (void)g_screen->title();
    }
    if (g_screen->each) g_screen->each();
}
template <class Until> bool Wait(Until until) {
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5); std::chrono::steady_clock::now() < end;) {
        Frame();
        if (until()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}
void Frames(int n) { while (n-- > 0) Frame(); }
void Press(uint32_t button) { Frame(button); Frame(); }

FsGameMenu::Button Find(const std::string& label) {
    std::string all;
    for (FsGameMenu::Button& button : g_screen->buttons()) {
        if (button.label.rfind(label, 0) == 0) return button;
        all += button.label + " | ";
    }
    throw std::runtime_error("no button " + label + " among " + all);
}
void Choose(const std::string& label) {
    const FsGameMenu::Button button = Find(label);
    if (button.chosen) button.chosen(); else if (button.change) button.change(0);
    Frame();
}
// A choice in a row, and what a row shows: the text of a choice, or the value beside the name.
void Pick(const std::string& label, const std::string& choice) {
    const FsGameMenu::Row row = Find(label).row;
    const auto at = std::ranges::find(row.texts, choice);
    CHECK(row.kind == FsGameMenu::Row::Kind::Choices && at != row.texts.end());
    row.pick(static_cast<int>(at - row.texts.begin()));
    Frame();
}
std::string Shows(const std::string& label) {
    const FsGameMenu::Row row = Find(label).row;
    return row.texts.at(row.kind == FsGameMenu::Row::Kind::Choices ? static_cast<size_t>(row.at) : 0);
}
void Type(const std::string& label, const std::string& text) {
    Choose(label);
    FsGameMenu::Field* field = std::exchange(FsGameMenu::parts::g_typing, nullptr);
    CHECK(field != nullptr);
    field->text = text;
    field->done();
    Frame();
}
bool On(const FsGameMenu::Screen& screen) { return g_screen == &screen; }
bool Has(const std::string& what) { return std::ranges::any_of(g_screen->buttons(), [&](const auto& b) { return b.label.rfind(what, 0) == 0; }); }

Peer& Host(const std::string& name, netplay::Listing listing) {
    Peer& peer = g_peers.emplace_back();
    CHECK(peer.client.create(FsOnline::Server(), name, FsOnline::Build()));
    CHECK(Wait([&] { return peer.client.features() != 0; }));
    CHECK(peer.client.listRoom(listing));
    CHECK(Wait([&] { return peer.client.listState() == netplay::ListState::On; }));
    return peer;
}

void MakeAndChange() {
    Peer& reader = g_peers.emplace_back();
    CHECK(reader.client.browse(FsOnline::Server(), FsOnline::Build()));

    // Private, unless the player says otherwise.
    Choose("Make a room");
    Frame();    // the online agreement
    CHECK(On(OnlineListing::Form()) && !Has("Title"));
    Choose("Open the room");
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(On(OnlineMenu::Lobby()));
    CHECK(OnlineRoom::MoveSeconds() == 0 && OnlineRoom::Listed() == OnlineRoom::InList::Private);
    Frames(50);
    CHECK(reader.client.roomList().rooms.empty());

    g_mods = {{"both", {}, FsMods::Listed::State::On, "", true}, {"off", {}, FsMods::Listed::State::None, "", false, false, true}, {"files", {}, FsMods::Listed::State::None, "", true},
              {"new files", {}, FsMods::Listed::State::None, "", true, true}, {"failed", {}, FsMods::Listed::State::Off, "", false}};
    Choose("Settings");
    Pick("Who can join", "Anyone");
    CHECK(Shows("Who can join") == "Anyone" && Shows("Title") == "Player's room" && Shows("Time for a turn") == "2 min");
    // Extra time, which only makes sense with a limit.
    CHECK(Shows("Extra time") == "2 min" && Shows("Turns to earn it") == "4");
    Pick("Turns to earn it", "6");
    Pick("Extra time", "1 min");
    CHECK(OnlineRoom::ExtraSeconds() == 60 && OnlineRoom::ExtraEvery() == 6);
    Pick("Extra time", "None");
    CHECK(!Has("Turns to earn it"));
    Pick("Extra time", "2 min");
    Type("Title", "Quick game, all welcome");
    Type("Description", "New players are fine.");
    Choose("Board");
    Choose("Sky");
    Choose("Done");
    CHECK(On(OnlineMenu::Lobby()));
    CHECK(Wait([&] { return reader.client.roomList().rooms.size() == 1; }));
    const netplay::ListedRoom room = reader.client.roomList().rooms[0];
    CHECK(room.title == "Quick game, all welcome" && room.description == "New players are fine." && room.board == "SkyHarbour");
    CHECK(room.boardKind == netplay::BoardKind::Custom && room.mods == 2 && room.seconds == 120);
    CHECK(Wait([] { return OnlineRoom::Listed() == OnlineRoom::InList::Yes; }));

    // Somebody walks in, and the host sends them away for good.
    Peer& guest = g_peers.emplace_back();
    CHECK(guest.client.joinListed(FsOnline::Server(), room.id, "Mallory", FsOnline::Build()));
    CHECK(Wait([] { return OnlineRoom::PlayerCount() == 2; }));
    Choose("Players");
    CHECK(Has("Player (you)"));
    Choose("Mallory");
    CHECK(Has("Remove"));
    Choose("Remove");
    CHECK(g_said.find("same home network") != std::string::npos);
    CHECK(Wait([&] { return guest.closed == netplay::ErrorCode::Removed; }));
    CHECK(On(OnlineListing::Players()));
    CHECK(guest.client.joinListed(FsOnline::Server(), room.id, "Mallory", FsOnline::Build()));
    guest.closed = netplay::ErrorCode::None;
    CHECK(Wait([&] { return guest.closed != netplay::ErrorCode::None; }));
    CHECK(OnlineRoom::PlayerCount() == 1);

    // Private again, and then gone. The next room begins as a private one.
    Choose("Player");
    g_next = &OnlineMenu::Lobby();
    Frame();
    Choose("Settings");
    Pick("Who can join", "Friends");
    CHECK(Shows("Time for a turn") == "None" && !Has("Extra time"));
    Choose("Done");
    CHECK(Wait([&] { return reader.client.roomList().rooms.empty(); }));
    Choose("Settings");
    Pick("Who can join", "Anyone");
    Choose("Done");
    CHECK(Wait([&] { return reader.client.roomList().rooms.size() == 1; }));
    Choose("Close the room");
    CHECK(Wait([&] { return reader.client.roomList().rooms.empty(); }));
    CHECK(On(OnlineMenu::Main()));
    Choose("Make a room");
    CHECK(Shows("Who can join") == "Friends");
    g_screen->back();
    Frame();
    g_peers.clear();
}

void Click(float x, float y) {    // in the panel's units
    const float half = FsPictureText::Picture()->halfWidth;
    g_pointer = {x / half, y / 240 - 1, true, true, true};
    g_click = true;
    Frame();
    g_pointer = {};
    Frame();
}

void Browse(Runner& runner, const std::string& picture) {
    using netplay::BoardKind;
    constexpr uint32_t kUp = 8, kDown = 4, kRight = 2, kOk = 0x800;
    const auto draw = [&](const std::string& file) {
        FsRoomBrowser::BetweenFrames();
        runner.takeFonts();
        runner.frame(1);
        CHECK(file.empty() || runner.shot(file));
    };
    Choose("Find a room");
    CHECK(On(FsRoomBrowser::Screen()));
    Frames(100);
    draw("");
    Host("Lena", {"Stock market experts", "", BoardKind::Custom, "Alltrades Abbey 2", 0, 90});
    Host("Old Tom", {"Slow evening match", "No hurry.", BoardKind::Undecided, "", 0, 0});
    Host("Priya", {"Double salary madness", "", BoardKind::Original, "Ghost Ship", 2, 30});
    Host("Marco", {"Learning custom boards", "", BoardKind::Custom, "Sky Harbour", 0, 60});
    netplay::ListedRoom first;
    Peer& dana = Host("Dana", {"Quick game, all welcome", "New players are fine. We play for about an hour, maybe two.", BoardKind::Original, "Castle Trodain", 0, 60});
    Frames(50);

    // The selection is on the oldest room, which came first; go to the top, and further to the filters.
    for (int i = 0; i < 4; ++i) Press(kUp);
    draw(picture);
    g_wide = 1;
    Press(kUp);
    Press(kOk);    // Boards: original
    Press(kOk);    // Boards: custom
    Press(kDown);
    // The first of the two custom boards is Marco's. A new room above it must not move the selection.
    Peer& zoe = Host("Zoe", {"Another custom one", "", BoardKind::Custom, "", 1, 60});
    Frames(50);
    Press(kOk);
    CHECK(On(OnlineMenu::Lobby()));
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(OnlineRoom::Players()[0] == "Marco" && !OnlineRoom::IsHost());
    CHECK(Shows("Match") == "Waiting for the host" && Has("Time for a turn") && !Find("Players").chosen);
    Choose("Leave the room");
    CHECK(On(FsRoomBrowser::Screen()));    // the filters are as they were
    CHECK(Wait([] { return FsRoomBrowser::Screen().buttons()[0].help.find("Choose") == 0; }));

    // The selected room goes. A press right then must not lead into the one that takes its place.
    Press(kUp);
    zoe.client.leave();
    CHECK(Wait([&] { return g_server->roomCount() == 5; }));
    Press(kUp); Press(kDown);
    Press(kOk);
    CHECK(On(FsRoomBrowser::Screen()));
    Frames(40);

    // The mouse: the filter for boards back to all, then the first row, then Join.
    Click(-240, 145);
    Click(-100, 180);
    draw("");
    Click(180, 360);
    CHECK(On(OnlineMenu::Lobby()));
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(OnlineRoom::Players()[0] == "Dana");
    // The host closes: back to the list, with the reason.
    dana.client.leave();
    CHECK(Wait([] { return On(FsRoomBrowser::Screen()); }));
    CHECK(!g_said.empty());

    // Mods: with. Only Priya's is left. Her room closes, and nothing fits.
    CHECK(Wait([] { return FsRoomBrowser::Screen().buttons()[0].help.find("Choose") == 0; }));
    Frames(100);
    draw("");
    Click(-160, 145); Click(-160, 145);
    for (int i = 0; i < 200; ++i) { Frame(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }    // presses rest a moment after the selected room has gone
    Press(kDown);
    Press(kOk);
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(OnlineRoom::Players()[0] == "Priya");
    Choose("Leave the room");

    // The server goes away, and comes back.
    const auto connected = [] { return g_screen->buttons().front().help != " "; };
    CHECK(Wait(connected));
    g_server.reset();
    CHECK(Wait([&] { return !connected(); }));
    Press(kOk);
    CHECK(On(FsRoomBrowser::Screen()));
    draw("");
    // The agreement is taken back in the menu bar.
    FsPrivacy::g_accepted = false;
    Frames(2);
    CHECK(On(OnlineMenu::Main()));
    (void)kRight;
}

// Links to rooms. The main menu is the only place where one is answered without being in our own screens already.
void Invite() {
    // Where the game keeps the number of the open scene: a pointer, and the number in what it points to.
    static std::array<uint8_t, MemoryInline::kPageSize> page{};
    constexpr uint32_t kFirst = 0x80800000u, kAt = 0x80817DC4u, kScenes = 0x80810000u;
    MemoryInline::g_fullReadablePageBias[kFirst >> MemoryInline::kPageShift] = reinterpret_cast<uintptr_t>(page.data()) - kFirst + 1;
    const auto store = [](uint32_t at, uint32_t value) { for (int i = 0; i < 4; ++i) page[at - kFirst + i] = static_cast<uint8_t>(value >> (24 - 8 * i)); };
    store(kAt, kScenes);
    const auto menus = [&](int32_t number) { store(kScenes + 0x2A8u, static_cast<uint32_t>(number)); };
    const auto step = [] {
        FsInvitation::EveryFrame();
        if (g_invited == nullptr) FsInvitation::OnScreen(*g_screen);
        Frame();
    };
    const auto mainMenu = [&] {    // what fs_game_menu.cpp does there
        FsInvitation::EveryFrame();
        if (g_invited == nullptr) return false;
        g_next = g_invited;
        menus(18);
        g_said.clear();
        FsInvitation::EveryFrame();
        Frame();    // the screen is made, and looked after, before OnScreen is called
        CHECK(Has("Join") && g_said.empty());
        step();
        return true;
    };
    const auto link = [](const std::string& room) { return "suit-yourself://join/" + room; };
    FsPrivacy::g_accepted = false;
    g_peers.clear();
    Peer& lena = g_peers.emplace_back();
    CHECK(lena.client.create(FsOnline::Server(), "Lena", FsOnline::Build()));
    CHECK(Wait([&] { return !lena.client.roomCode().empty(); }));

    menus(12);
    CHECK(!mainMenu());
    FsInvitation::Take(link(lena.client.roomCode()));
    menus(-1);    // in a match: nothing happens until the main menu
    CHECK(!mainMenu());
    menus(12);
    CHECK(mainMenu());
    CHECK(g_screen->title() == "You're invited to a room" && Shows("Room") == "Private room");
    for (const auto& button : g_screen->buttons())    // a stream must not show the code
        CHECK((button.label + button.help).find(lena.client.roomCode()) == std::string::npos && std::ranges::none_of(button.row.texts, [&](const auto& text) { return text.find(lena.client.roomCode()) != std::string::npos; }));
    Frames(50);
    CHECK(OnlineRoom::Where() == OnlineRoom::State::None && lena.joined == 0);    // not before the player says so
    Choose("Not now");
    step();
    CHECK(OnlineRoom::Where() == OnlineRoom::State::None);

    // On another server: asks before it changes. Then the agreement, and then the room.
    g_screen = &OnlineMenu::Main();
    FsInvitation::Take(link(lena.client.roomCode()));
    step();
    g_otherServer = true; g_yes = false;
    Choose("Join");
    CHECK(g_otherServer && g_said.find("Change to ours") != std::string::npos && OnlineRoom::Where() == OnlineRoom::State::None);
    g_yes = true;
    Choose("Join");
    CHECK(!g_otherServer);
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(FsPrivacy::g_accepted && On(OnlineMenu::Lobby()) && OnlineRoom::Players()[0] == "Lena");

    // The same link again does nothing. One to another room asks before it leaves this one.
    g_said.clear();
    FsInvitation::Take(link(lena.client.roomCode()));
    step();
    CHECK(On(OnlineMenu::Lobby()) && g_said.empty());
    FsInvitation::Take(link("nonsense"));    // no reason to leave the room
    step();
    CHECK(OnlineRoom::Where() == OnlineRoom::State::Open && g_said.find("doesn't lead to a room") != std::string::npos);
    Peer& zoe = Host("Zoe", {"Another one", "", netplay::BoardKind::Undecided, "", 0, 0});
    netplay::ListedRoom listed;
    Peer& reader = g_peers.emplace_back();
    CHECK(reader.client.browse(FsOnline::Server(), FsOnline::Build()));
    CHECK(Wait([&] { return reader.client.roomList().rooms.size() == 1; }));
    FsInvitation::Take(link(reader.client.roomList().rooms[0].id));
    g_yes = false;
    step();
    CHECK(OnlineRoom::Where() == OnlineRoom::State::Open && g_said.find("Leave this") != std::string::npos);
    FsInvitation::Take(link(reader.client.roomList().rooms[0].id));
    g_yes = true;
    step();
    CHECK(OnlineRoom::Where() == OnlineRoom::State::None && Shows("Room") == "Public room");
    Choose("Join");
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    CHECK(OnlineRoom::Players()[0] == "Zoe");
    // The room closes, and its link leads nowhere: the player hears why.
    const std::string gone = reader.client.roomList().rooms[0].id;
    zoe.client.leave();
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::None; }));
    g_said.clear();
    FsInvitation::Take(link(gone));
    step();
    Choose("Join");
    CHECK(Wait([] { return !g_said.empty(); }));
    std::printf("a room that is gone: %s\n", g_said.c_str());
    CHECK(OnlineRoom::Where() == OnlineRoom::State::None);

    // Links that can't be used.
    for (const auto& [text, answer] : {std::pair<std::string, std::string>{link("nonsense"), "doesn't lead to a room"}, {"suit-yourself://make/ABC", "newer version"}}) {
        g_screen = &OnlineMenu::Main();
        g_said.clear();
        FsInvitation::Take(text);
        step(); step();
        CHECK(g_said.find(answer) != std::string::npos);
    }
    g_screen = &OnlineMenu::Main();
    FsInvitation::Take("suit-yourself://");    // only starts the game
    step();
    CHECK(On(OnlineMenu::Main()));

    // The host's own link, copied in the lobby.
    Choose("Make a room");
    Choose("Open the room");
    CHECK(Wait([] { return OnlineRoom::Where() == OnlineRoom::State::Open; }));
    Choose("Code");
    CHECK(g_copied == "https://suit-yourself.synack.live/join#" + OnlineRoom::Code());
    g_otherServer = true;    // where a link would lead to the wrong server
    Choose("Code");
    CHECK(g_copied == OnlineRoom::Code());
    g_otherServer = false;
    Choose("Close the room");
    g_peers.clear();
}

void Start() {
    netplay::ServerConfig config;
    config.listEveryMs = 0;
    config.bindAddress = "127.0.0.1";
    g_server = std::make_unique<netplay::Server>(config);
    if (const std::string problem = g_server->start(); !problem.empty()) throw std::runtime_error(problem);
    g_port = g_server->port();
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        Runner runner(1280, 960, 1.0f);
        runner.under = [] {
            const auto p = FsPictureText::Picture();
            ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(105, 185, 235, 255));
            FsPictureText::Write(*ImGui::GetBackgroundDrawList(), p->at(-250, 60), 30 * p->unit, IM_COL32_WHITE, "(the game's title bar and help line)", 500 * p->unit);
            FsRoomBrowser::Draw();
        };
        Start();
        g_screen = &OnlineMenu::Main();
        MakeAndChange();
        std::printf("making and changing a room: passed\n");
        Browse(runner, argv[1]);
        std::printf("finding a room: passed\n");
        Start();
        g_screen = &OnlineMenu::Main();
        Invite();
        std::printf("links to rooms: passed\n");
    } catch (const std::exception& problem) {
        std::printf("FAILED: %s\n", problem.what());
        std::fflush(stdout);
        std::_Exit(1);
    }
}
