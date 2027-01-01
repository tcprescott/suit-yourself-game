// The room browser: filters on top, the rooms on the left, and what the selected one says on the right.
//
// The screen itself is one of ours in the game's menus (fs_game_menu.h) with a single empty button below the picture, so
// the title bar, the help line and Back are the game's. The rest is drawn here, and the buttons are read here.
//
// What the rooms say comes from strangers. The server and libs/netplay have checked it, and it is only drawn, never put
// in the game's own texts.
#include "fs_room_browser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "fs_game_menu_parts.h"
#include "fs_input.h"
#include "fs_online.h"
#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_panel_art.h"
#include "fs_picture_text.h"
#include "fs_privacy.h"
#include "fs_turn_limit.h"
#include "netplay/client.h"
#include "runtime_log.h"

namespace FsRoomBrowser {
using namespace FsGameMenu;
using namespace FsGameMenu::parts;
using netplay::BoardKind;
using netplay::ListedRoom;
namespace {

// ---- the list, and what is chosen in it ----

std::unique_ptr<netplay::Client> g_client;
bool g_arrived = false;        // the list is here
std::string g_problem;         // why it isn't, or empty
int g_open = 0;                // frames in which the screen still counts as open: it doesn't run in every one

enum Chip { kBoards, kMods, kSeats, kChips };
std::array<int, kChips> g_filters{};                    // which of its choices each filter is at
constexpr std::array<int, kChips> kChoices = {3, 3, 3};    // all, original, custom; all, without, with; one free seat, two, three
int g_chip = -1;               // the filter that is selected, or -1 when it is a room
std::string g_room;            // the id of the selected room
int g_row = 0, g_first = 0;    // where it is among those shown, and the first one in view
int g_hold = 0;                // frames in which nobody is joined: the selection has just moved by itself
bool g_join = false, g_retry = false;

bool Fits(const ListedRoom& room) {
    const int boards = g_filters[kBoards], mods = g_filters[kMods];
    if (boards == 1 && room.boardKind != BoardKind::Original) return false;
    if (boards == 2 && room.boardKind != BoardKind::Custom) return false;
    if (mods != 0 && (room.mods != 0) != (mods == 2)) return false;
    return static_cast<int>(room.maxPlayers) - static_cast<int>(room.players.size()) > g_filters[kSeats];
}

std::vector<const ListedRoom*> Shown() {
    std::vector<const ListedRoom*> shown;
    if (g_client && g_arrived) for (const ListedRoom& room : g_client->roomList().rooms) if (Fits(room)) shown.push_back(&room);
    return shown;
}

// Panel, in 480ths of the picture's height; x counts from the middle.
constexpr float kHalf = 280, kTop = 119, kBottom = 395, kChipTop = 131, kChipHigh = 22, kListLeft = -266, kListRight = 68, kListTop = 163, kRowHigh = 38.5f,
                kRowNext = 43, kCardLeft = 84, kCardRight = 266, kCardBottom = 379, kJoinLeft = 93, kJoinRight = 257, kJoinTop = 347, kJoinBottom = 372;
constexpr int kRows = 5;
std::array<std::pair<float, float>, kChips> g_chipPlaces{};    // left and right of the filters, as they were drawn

void Select(int row, const std::vector<const ListedRoom*>& shown) {
    if (shown.empty()) {
        g_room.clear();
        g_row = g_first = 0;
        return;
    }
    g_row = std::clamp(row, 0, static_cast<int>(shown.size()) - 1);
    g_room = shown[static_cast<size_t>(g_row)]->id;
    g_first = std::clamp(g_first, std::max(0, g_row - kRows + 1), g_row);
    g_first = std::min(g_first, std::max(0, static_cast<int>(shown.size()) - kRows));
}

// The list or a filter has changed. The selected room stays selected wherever it is now.
void Tidy() {
    const auto shown = Shown();
    const auto found = std::ranges::find(shown, g_room, [](const ListedRoom* room) { return room->id; });
    if (found == shown.end()) g_hold = 30;    // so that a press meant for a room that has just gone doesn't join another
    Select(found == shown.end() ? g_row : static_cast<int>(found - shown.begin()), shown);
}

void Connect() {
    g_problem.clear();
    g_arrived = false;
    g_client = std::make_unique<netplay::Client>(FsOnline::ClientSettings());
    if (g_client->browse(FsOnline::Connect(), FsOnline::Build())) return;
    g_problem = FsOnline::Describe(netplay::ErrorCode::CannotConnect);
    g_client.reset();
}

void Poll() {
    if (!g_client) return;
    g_client->poll();
    for (netplay::Event event; g_client && g_client->nextEvent(event);) {
        if (event.type == netplay::Event::Type::RoomList) {
            if (!std::exchange(g_arrived, true)) RT_LOG(RT_TAG_RUNTIME) << "Online: " << g_client->roomList().rooms.size() << " public rooms" << std::endl;
            Tidy();
        } else if (event.type == netplay::Event::Type::Closed) {
            g_problem = event.error == netplay::ErrorCode::BadMessage ? Words("This server has no list of rooms.", "Ce serveur n'a pas de liste de salles.", "Este servidor no tiene lista de salas.")
                                                                      : FsOnline::Describe(event.error);
            RT_LOG(RT_TAG_RUNTIME) << "Online: the list of rooms closed: " << g_problem << (event.text.empty() ? "" : " (" + event.text + ")") << std::endl;
            g_client.reset();
            g_arrived = false;
        }
    }
}

// ---- in words ----

std::string ChipText(int chip) {
    const int now = g_filters[static_cast<size_t>(chip)];
    if (chip == kBoards) return now == 0   ? Words("Boards: all", "Plateaux : tous", "Tableros: todos")
                                : now == 1 ? Words("Boards: original", "Plateaux : originaux", "Tableros: originales")
                                           : Words("Boards: custom", "Plateaux : perso", "Tableros: propios");
    if (chip == kMods) return now == 0 ? Words("Mods: all", "Mods : tous", "Mods: todos") : now == 1 ? Words("Mods: without", "Mods : sans", "Mods: sin") : Words("Mods: with", "Mods : avec", "Mods: con");
    return Words("Free seats: ", "Places libres : ", "Puestos libres: ") + std::to_string(now + 1) + "+";
}
std::string BoardText(BoardKind kind) {
    return kind == BoardKind::Original ? Words("Original board", "Plateau original", "Tablero original")
           : kind == BoardKind::Custom ? Words("Custom board", "Plateau perso", "Tablero propio")
                                       : Words("Board not decided", "Plateau à choisir", "Tablero por decidir");
}
std::string ModsText(int count) {    // after the board
    return count == 0 ? Words("no mods", "sans mods", "sin mods") : std::to_string(count) + (count == 1 ? " mod" : " mods");
}
std::string AgeText(int minutes) {
    if (minutes == 0) return Words("Just opened", "Vient d'ouvrir", "Recién abierta");
    return Words("Open for ", "Ouverte depuis ", "Abierta hace ") + (minutes < 60 ? std::to_string(minutes) + " min" : std::to_string(minutes / 60) + " h");
}
std::string CountText(size_t count) {
    return std::to_string(count) + (count == 1 ? Words(" room", " salle", " sala") : Words(" rooms", " salles", " salas"));
}

std::string Help() {
    if (g_chip >= 0) return Words("This filter decides which rooms are shown.", "Ce filtre décide quelles salles sont affichées.", "Este filtro decide qué salas se muestran.");
    if (!g_client || !g_arrived) return " ";    // A button that starts without a help line never gets one.
    const netplay::RoomList& list = g_client->roomList();
    if (list.newerGames != 0) return CountText(list.newerGames) + Words(" can only be joined with a newer version of the game.", " : il faut une version plus récente du jeu.", ": hace falta una versión más nueva del juego.");
    if (list.olderGames != 0) return CountText(list.olderGames) + Words(" can only be joined with an older version of the game.", " : il faut une version plus ancienne du jeu.", ": hace falta una versión anterior del juego.");
    return Words("Choose a room to join.", "Choisissez une salle à rejoindre.", "Elige una sala para entrar.");
}

// ---- what the player does ----

void Change(int chip, int by) {
    int& filter = g_filters[static_cast<size_t>(chip)];
    const int count = kChoices[static_cast<size_t>(chip)];
    filter = (filter + by + count) % count;
    Tidy();
}

void Confirm() {
    if (!g_client) g_retry = true;
    else if (g_chip >= 0) Change(g_chip, 1);
    else if (!g_room.empty() && g_hold == 0) g_join = true;
}

void Press(uint32_t pressed) {
    const auto shown = Shown();
    if ((pressed & kUp) != 0) {
        if (g_chip < 0 && g_row == 0) g_chip = 0;
        else if (g_chip < 0) Select(g_row - 1, shown);
    }
    if ((pressed & kDown) != 0) {
        if (g_chip >= 0) {
            if (!shown.empty()) g_chip = -1;
        } else {
            Select(g_row + 1, shown);
        }
    }
    if (const int way = (pressed & kLeft) != 0 ? -1 : (pressed & kRight) != 0 ? 1 : 0; way != 0) {
        if (g_chip >= 0) g_chip = (g_chip + way + kChips) % kChips;
        else Select(g_row + way * kRows, shown);
    }
    if ((pressed & kOk) != 0) Confirm();
}

// True when the click was on the panel.
bool Click(float x, float y) {
    if (std::abs(x) > kHalf || y < kTop || y > kBottom) return false;
    if (y >= kChipTop && y < kChipTop + kChipHigh)
        for (int i = 0; i < kChips; ++i)
            if (const auto [left, right] = g_chipPlaces[static_cast<size_t>(i)]; x >= left && x < right) {
                g_chip = i;
                Change(i, 1);
            }
    const auto shown = Shown();
    if (!g_client) {
        if (y > kListTop) g_retry = true;
    } else if (x >= kListLeft && x < kListRight && y >= kListTop) {
        const int row = static_cast<int>((y - kListTop) / kRowNext);
        if (row >= kRows || y - kListTop - kRowNext * static_cast<float>(row) > kRowHigh || g_first + row >= static_cast<int>(shown.size())) return true;
        g_chip = -1;
        Select(g_first + row, shown);
    } else if (!g_room.empty() && g_hold == 0 && x >= kJoinLeft && x < kJoinRight && y >= kJoinTop && y < kJoinBottom) {
        g_join = true;
    }
    return true;
}

// ---- the picture ----

using FsPanelArt::kInk, FsPanelArt::kSoft, FsPanelArt::kWhite;

void DrawRoom(ImDrawList& list, const FsPictureText::Area& p, const ListedRoom& room, float y, bool selected) {
    using FsPictureText::Side;
    using FsPictureText::Write;
    const float u = p.unit;
    FsPanelArt::Row(list, p, {kListLeft, y, kListRight, y + kRowHigh}, "", "", selected);
    if (selected && g_chip < 0) list.AddRect(p.at(kListLeft - 2, y - 2), p.at(kListRight + 2, y + kRowHigh + 2), IM_COL32(255, 255, 255, 235), 2 * u, 0, 1.8f * u);
    const ImU32 soft = selected ? kWhite : IM_COL32(227, 220, 255, 255);
    const float left = kListLeft + 9, right = kListRight - 9;
    Write(list, p.at(left, y + 3), 16 * u, kWhite, room.title, (right - left - 38) * u, Side::Left, 0.35f * u);
    Write(list, p.at(right, y + 3), 16 * u, kWhite, std::to_string(room.players.size()) + "/" + std::to_string(room.maxPlayers), 34 * u, Side::Right, 0.35f * u);
    Write(list, p.at(left, y + 20), 13 * u, soft, room.players.empty() ? "" : room.players.front(), 125 * u, Side::Left, 0.15f * u);
    Write(list, p.at(right, y + 20), 13 * u, soft, BoardText(room.boardKind) + (room.mods == 0 ? "" : ", " + ModsText(room.mods)), 200 * u, Side::Right, 0.15f * u);
}

void DrawCard(ImDrawList& list, const FsPictureText::Area& p, const ListedRoom& room) {
    using FsPictureText::Side;
    using FsPictureText::Write;
    const float u = p.unit, left = kCardLeft + 10, most = (kCardRight - kCardLeft - 20) * u;
    list.AddRectFilled(p.at(kCardLeft, kListTop), p.at(kCardRight, kCardBottom), IM_COL32(255, 255, 255, 150), 5 * u);
    ImVec2 at = p.at(left, kListTop + 6);
    at.y += FsPictureText::WriteParagraph(list, at, 17 * u, kInk, room.title, most, 2, 0.35f * u) + 2 * u;
    FsPictureText::WriteParagraph(list, at, 13 * u, kSoft, room.description, most, 3, 0.15f * u);
    std::string names;
    for (const std::string& name : room.players) names += (names.empty() ? "" : ", ") + name;
    Write(list, p.at(left, 263), 15 * u, kInk, names, most, Side::Left, 0.3f * u);
    const std::string time = room.seconds == 0 ? Words("No time limit", "Sans limite de temps", "Sin límite de tiempo")
                                               : OnlineTimer::LimitText(room.seconds) + Words(" for a turn", " par tour", " por turno");
    const std::array<std::string, 4> facts = {room.board,
                                              BoardText(room.boardKind) + ", " + ModsText(room.mods), time, AgeText(room.minutes)};
    for (size_t i = 0; i < facts.size(); ++i) Write(list, p.at(left, 281 + 15 * static_cast<float>(i)), 13 * u, kSoft, facts[i], most, Side::Left, 0.15f * u);
    FsPanelArt::Go(list, p, {kJoinLeft, kJoinTop, kJoinRight, kJoinBottom}, Words("Join", "Rejoindre", "Entrar"), "", false);
}

void DrawPanel(ImDrawList& list, const FsPictureText::Area& p) {
    using FsPictureText::Side;
    using FsPictureText::Write;
    const float u = p.unit;
    FsPanelArt::Frame(list, p, {-kHalf, kTop, kHalf, kBottom});

    const auto shown = Shown();
    float x = kListLeft;
    for (int i = 0; i < kChips; ++i) {
        const std::string text = ChipText(i);
        const float width = FsPictureText::Width(14 * u, text) / u + 20;
        // Lit when it hides rooms.
        FsPanelArt::Pill(list, p, {x, kChipTop, x + width, kChipTop + kChipHigh}, text, g_filters[static_cast<size_t>(i)] != 0, g_chip == i);
        g_chipPlaces[static_cast<size_t>(i)] = {x, x + width};
        x += width + 7;
    }
    if (g_arrived) Write(list, p.at(kCardRight, kChipTop + 2.5f), 14 * u, kSoft, CountText(shown.size()), (kCardRight - x) * u, Side::Right, 0.2f * u);

    if (shown.empty()) {
        const bool filtered = g_client && g_arrived && !g_client->roomList().rooms.empty();
        const std::string text = !g_client    ? g_problem + " " + Words("Press here to try again.", "Appuyez ici pour réessayer.", "Pulsa aquí para reintentar.")
                                 : !g_arrived ? Words("Looking for rooms", "Recherche de salles", "Buscando salas")
                                 : filtered   ? Words("No room fits these filters.", "Aucune salle ne correspond à ces filtres.", "Ninguna sala encaja con estos filtros.")
                                              : Words("No public rooms are open right now. Make one, and others can find it here.", "Aucune salle publique n'est ouverte. Créez-en une, et d'autres la trouveront ici.",
                                                      "Ahora no hay salas públicas abiertas. Crea una y otros la encontrarán aquí.");
        FsPictureText::WriteLines(list, p.at(0, (kListTop + kCardBottom) / 2), 18 * u, kInk, text, 420 * u, 0.3f * u);
        return;
    }
    for (int i = 0; i < kRows && g_first + i < static_cast<int>(shown.size()); ++i)
        DrawRoom(list, p, *shown[static_cast<size_t>(g_first + i)], kListTop + kRowNext * static_cast<float>(i), g_first + i == g_row);
    FsPanelArt::ScrollBar(list, p, {kListRight + 5, kListTop, kListRight + 9, kListTop + kRowNext * kRows - 4}, static_cast<size_t>(g_first), kRows, shown.size());
    DrawCard(list, p, *shown[static_cast<size_t>(std::min(g_row, static_cast<int>(shown.size()) - 1))]);
}

} // namespace

const FsGameMenu::Screen& Screen() {
    static const FsGameMenu::Screen screen{
        .title = [] { return Words("Find a room", "Trouver une salle", "Buscar una sala"); },
        .buttons = [] { return std::vector<Button>{{"", Help(), {}}}; },
        .parent = &OnlineMenu::Main(),
        .each = [] {
            if (!FsPrivacy::Accepted()) return BackTo(OnlineMenu::Main());    // taken back in the menu bar; TakeButtons ends the connection
            if (g_open == 0) {
                g_chip = -1;
                g_join = g_retry = false;
                Connect();
            }
            g_open = 4;
            if (std::exchange(g_retry, false)) Connect();
            Poll();
            static std::string help;
            if (std::string now = Help(); now != help) {
                help = std::move(now);
                Refresh();
            }
            if (!std::exchange(g_join, false) || g_room.empty()) return;
            OnlineRoom::JoinListed(g_room);
            OnlineMenu::OpenLobby(Screen());
        },
        .icon = 3,
        .lower = 1000};
    return screen;
}

void TakeButtons(uint32_t& hold, uint32_t& other) {
    static uint32_t before = 0;
    static int frames = 0;
    const uint32_t now = hold | other;
    if (g_open == 0) {
        before = now;    // what opened the screen isn't for the panel
        return;
    }
    if (--g_open == 0) {
        g_client.reset();
        g_arrived = false;
        g_problem.clear();
        return;
    }
    if (g_hold > 0) --g_hold;
    constexpr uint32_t kWays = kUp | kDown | kLeft | kRight;
    constexpr int kFirst = 18, kThen = 5;    // frames until a button that is held counts again, as in the other screens
    frames = now != 0 && now == before ? frames + 1 : 0;
    const bool again = frames >= kFirst && (frames - kFirst) % kThen == 0;
    if (const uint32_t pressed = (now & ~before) | (again ? now & kWays : 0); pressed != 0) Press(pressed);
    before = now;
    FsInput::WheelPresses(kUp, kDown);
    if (const FsInput::Pointer pointer = FsInput::GetPointer(); pointer.active && pointer.inside) {
        if (const auto picture = FsPictureText::Picture()) {
            const float x = pointer.x * picture->halfWidth, y = (pointer.y + 1) * 240;
            if (std::abs(x) <= kHalf && y >= kTop && y <= kBottom && FsInput::TakeClick()) Click(x, y);
        }
    }
    hold &= kCancel;
    other &= kCancel;
}

void BetweenFrames() {
    if (g_open > 0) FsPictureText::NeedFont();
}

void Draw() {
    if (g_open == 0) return;
    if (const auto picture = FsPictureText::Picture()) DrawPanel(*ImGui::GetBackgroundDrawList(), *picture);
}

} // namespace FsRoomBrowser
