// The board browser: a search and two choices on top, the boards on the left, and the selected one on the right.
//
// As a screen it works like the room browser (fs_room_browser.cpp): one of ours in the game's menus with a single empty
// button below the picture, so the title bar, the help line and Back are the game's. Over the game's own list of boards
// it isn't a screen, because the game would forget who plays; there it also covers the help line.
//
// What the boards say comes from strangers. It is only drawn, never put in the game's own texts.
#include "fs_board_browser.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "boardeditor/preview.h"
#include "custom_boards.h"
#include "fs_downloads.h"
#include "fs_game_menu_parts.h"
#include "fs_input.h"
#include "fs_letters.h"
#include "fs_own_screens.h"
#include "fs_panel_art.h"

namespace FsBoardBrowser {
using namespace FsGameMenu;
using namespace FsGameMenu::parts;
using community::Entry;
using community::Status;
using FsPanelArt::Box;
namespace BoardBrowser {    // named, because the runtime's files are compiled together

// ---- what is chosen ----

enum class Show { All, Standard, Easy, Ready, Updates };
enum class Sort { ReadyFirst, Newest, Updated, Name };
enum class Focus { Search, Show, Sort, List, Actions };
enum { kShowPill, kSortPill };

struct Item {
    std::string key, name, by;
    std::optional<Entry> entry;    // on the community site
    uint32_t map = 0;              // its number in the game, when it can be played
    std::string problem;           // why it can't, although it is there
    bool have = false, update = false, media = false, easy = false;
};
struct Action {
    std::string text, extra;
    std::function<void()> run;
};

int g_screen = 0, g_gameList = 0;    // frames in which each still counts as open: they don't run in every one
bool g_over = false;                 // the browser is open over the game's list
bool g_easy = false;                 // the rules there
std::vector<Listed> g_listed;        // what is in it, while the browser is over it
unsigned g_listedChanged = 0;
uint32_t g_picked = 0;

Show g_show = Show::All;
Sort g_sort = Sort::Newest;
std::string g_text;
Focus g_focus = Focus::List;
int g_open = -1, g_option = 0;       // the pill whose choices are open, and the one selected there
size_t g_action = 0;
std::string g_sure;                  // the board whose Remove was pressed once
FsLetters g_letters;

std::vector<Item> g_items;
std::string g_selected;
int g_row = 0, g_first = 0, g_rested = 0;    // the selected item, the first one in view, and since when it is selected
size_t g_all = 0;
constexpr int kRows = 8;

bool IsOpen() { return g_screen > 0 || g_over; }
community::Boards& Site() { return FsDownloads::CommunityBoards(); }

std::string Lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return text;
}
std::string OneLine(std::string text) {
    for (char& c : text)
        if (static_cast<unsigned char>(c) < ' ') c = ' ';
    return text;
}

std::vector<Show> Shows() {
    if (g_over) return {Show::All, Show::Ready, Show::Updates};    // only boards for the rules that were chosen fit there
    return {Show::All, Show::Standard, Show::Easy, Show::Ready, Show::Updates};
}
std::vector<Sort> Sorts() {
    if (g_over) return {Sort::ReadyFirst, Sort::Newest, Sort::Name};
    return {Sort::Newest, Sort::Updated, Sort::Name};
}
std::string Name(Show show) {
    switch (show) {
    case Show::Standard: return Words("Standard Rules", "Règles standard", "Reglas normales");
    case Show::Easy: return Words("Easy Rules", "Règles simples", "Reglas sencillas");
    case Show::Ready: return g_over ? Words("Ready to play", "Prêts à jouer", "Listos para jugar") : Words("Downloaded", "Téléchargés", "Descargados");
    case Show::Updates: return Words("Updates", "Mises à jour", "Actualizaciones");
    default: return Words("All boards", "Tous les plateaux", "Todos los tableros");
    }
}
std::string Name(Sort sort) {
    switch (sort) {
    case Sort::ReadyFirst: return Words("Ready first", "Prêts d'abord", "Listos primero");
    case Sort::Updated: return Words("Last updated", "Mis à jour", "Actualizados");
    case Sort::Name: return Words("By name", "Par nom", "Por nombre");
    default: return Words("Newest first", "Récents d'abord", "Nuevos primero");
    }
}

// ---- the list ----

void Select(int row) {
    if (g_items.empty()) {
        g_selected.clear();
        g_row = g_first = 0;
        return;
    }
    g_row = std::clamp(row, 0, static_cast<int>(g_items.size()) - 1);
    if (const std::string& key = g_items[static_cast<size_t>(g_row)].key; key != g_selected) {
        g_selected = key;
        g_rested = 0;
        g_action = 0;
        g_sure.clear();
    }
    g_first = std::clamp(g_first, std::max(0, g_row - kRows + 1), g_row);
    g_first = std::min(g_first, std::max(0, static_cast<int>(g_items.size()) - kRows));
}

std::vector<Item> Gather() {
    const auto list = Site().list();
    const auto installed = Site().installed();
    std::map<uint32_t, std::string> names;    // of the game's list, without those that are on the site
    if (g_over) for (const Listed& board : g_listed) names.emplace(board.map, board.name);
    std::vector<Item> items;
    for (const Entry& entry : *list) {
        Item item{.key = entry.slug, .name = OneLine(entry.name), .by = OneLine(entry.authors), .entry = entry, .easy = entry.easy};
        if (const auto have = installed.find(entry.slug); have != installed.end()) {
            item.have = true;
            item.update = entry.updated > have->second.updated || entry.version != have->second.version;
            item.media = have->second.media;
            item.problem = CustomBoards::Problem(have->second.folder);
            item.map = CustomBoards::MapIn(have->second.folder);
            names.erase(item.map);
        }
        if (!g_over || entry.easy == g_easy) items.push_back(std::move(item));
    }
    for (const auto& [map, name] : names) items.push_back({.key = "#" + std::to_string(map), .name = OneLine(name), .map = map, .have = true, .media = true, .easy = g_easy});
    return items;
}

bool Fits(const Item& item, const std::string& text) {
    if (g_show == Show::Standard && item.easy) return false;
    if (g_show == Show::Easy && !item.easy) return false;
    if (g_show == Show::Ready && !item.have) return false;
    if (g_show == Show::Updates && !item.update) return false;
    return text.empty() || Lower(item.name).find(text) != std::string::npos || Lower(item.by).find(text) != std::string::npos;
}

// Makes the list again when something about it has changed. The selected board stays selected wherever it is then, unless
// the player changed what is shown: then the best match is on top.
void Follow() {
    static std::string before;
    static std::string asked;
    std::string ask = std::to_string(static_cast<int>(g_show)) + "/" + std::to_string(static_cast<int>(g_sort)) + "/" + g_text;
    const auto list = Site().list();
    std::string now = ask + "/" + std::to_string(reinterpret_cast<uintptr_t>(list.get())) + "/" + std::to_string(FsDownloads::BoardsVersion()) + "/" +
                      (g_over ? "o" : "-") + (g_easy ? "e" : "-") + std::to_string(g_listedChanged);
    if (now == before) return;
    before = std::move(now);
    const bool same = ask == asked;
    asked = std::move(ask);

    g_items = Gather();
    g_all = g_items.size();
    const std::string text = Lower(g_text);
    std::erase_if(g_items, [&](const Item& item) { return !Fits(item, text); });
    const auto uploaded = [](const Item& item) { return item.entry ? item.entry->uploaded : 0; };
    std::ranges::stable_sort(g_items, [&](const Item& a, const Item& b) {
        if (g_sort == Sort::ReadyFirst && a.have != b.have) return a.have;
        if (g_sort == Sort::Name || (g_sort == Sort::ReadyFirst && a.have)) return Lower(a.name) < Lower(b.name);
        if (g_sort == Sort::Updated && a.entry && b.entry) return a.entry->updated > b.entry->updated;
        return uploaded(a) > uploaded(b);
    });
    const auto found = std::ranges::find(g_items, g_selected, &Item::key);
    if (same && found != g_items.end()) return Select(static_cast<int>(found - g_items.begin()));
    g_first = 0;
    Select(0);
}

const Item* Selected() { return g_items.empty() ? nullptr : &g_items[static_cast<size_t>(std::min(g_row, static_cast<int>(g_items.size()) - 1))]; }

// The files of the selected board, for its picture. They are only asked for once the player stays on it.
std::shared_ptr<const community::Preview> Preview(const Item& item) {
    constexpr int kRest = 20;    // longer than it takes until a held button counts again
    return item.entry && g_rested >= kRest ? Site().preview(*item.entry) : nullptr;
}
community::Media MediaOf(const Item& item) {
    const auto preview = Preview(item);
    return preview && preview->ready ? Site().media(*item.entry, *preview) : community::Media{};
}

// ---- what can be done with a board ----

std::string Doing(const Status& status) {
    switch (status.step) {
    case Status::Step::Waiting: return Words("Waiting for the others", "En attente des autres", "Esperando a los demás");
    case Status::Step::Downloading: return Words("Downloading ", "Téléchargement ", "Descargando ") + (status.bytes >= 100000 ? community::sizeText(status.bytes) : "");
    case Status::Step::Unpacking: return Words("Unpacking", "Décompression", "Descomprimiendo");
    default: return {};
    }
}

std::vector<Action> Actions(const Item& item) {
    std::vector<Action> actions;
    const Status status = item.entry ? Site().status(item.entry->slug) : Status{};
    if (status.busy()) {
        actions.push_back({Words("Stop", "Arrêter", "Detener"), Doing(status), [slug = item.entry->slug] { Site().cancel(slug); }});
        return actions;
    }
    const auto install = [&](bool media) { return [entry = *item.entry, media] { Site().install(entry, media); }; };
    const community::Media media = item.entry && !item.media ? MediaOf(item) : community::Media{};
    const std::string size = media.bytes ? community::sizeText(*media.bytes) : std::string();
    if (!item.have) {
        if (!media.any()) {
            actions.push_back({Words("Download", "Télécharger", "Descargar"), "", install(true)});
        } else {
            actions.push_back({Words("Download", "Télécharger", "Descargar"),
                               (media.music ? Words("with music", "avec musique", "con música") : Words("with background", "avec décor", "con fondo")) + (size.empty() ? "" : ", " + size), install(true)});
            actions.push_back({Words("Only the board", "Sans extras", "Solo tablero"), "", install(false)});
        }
        return actions;
    }
    if (item.map != 0) {
        if (g_over) actions.push_back({Words("Choose", "Choisir", "Elegir"), "", [map = item.map] { g_picked = map; }});
        else actions.push_back({Words("Play", "Jouer", "Jugar"), item.easy ? Name(Show::Easy) : Name(Show::Standard), [map = item.map] {
                 CustomBoards::ChooseNext(map);
                 Leave(kFreePlay, true);
             }});
    }
    if (item.update) actions.push_back({Words("Update", "Mettre à jour", "Actualizar"), "", install(true)});
    else if (media.any()) actions.push_back({media.music ? Words("Add music", "La musique", "Añadir música") : Words("Add background", "Le décor", "Añadir fondo"), size, install(true)});
    if (item.entry) {
        const bool sure = g_sure == item.key;
        actions.push_back({sure ? Words("Really remove?", "Vraiment ?", "¿Seguro?") : Words("Remove", "Supprimer", "Eliminar"), "", [key = item.key, slug = item.entry->slug, sure] {
                               if (!sure) {
                                   g_sure = key;
                                   return;
                               }
                               g_sure.clear();
                               g_focus = Focus::List;    // another board takes its place
                               Site().clearStatus(slug);
                               Site().remove(slug);
                           }});
    }
    return actions;
}

// The line below the description, and whether it is bad news.
std::pair<std::string, bool> Note(const Item& item) {
    const Status status = item.entry ? Site().status(item.entry->slug) : Status{};
    if (!status.message.empty()) return {OneLine(status.message), status.step == Status::Step::Failed};
    if (!item.problem.empty()) return {Words("Can't be played: ", "Injouable : ", "No se puede jugar: ") + OneLine(item.problem), true};
    if (!item.entry || item.media) return {};
    if (const community::Media media = MediaOf(item); media.any())
        return {(media.music ? Words("Music from ", "Musique de ", "Música de ") : Words("Background from ", "Décor de ", "Fondo de ")) + media.site +
                    (media.music ? Words(". Some is from other games.", ". Elle peut venir d'autres jeux.", ". Puede ser de otros juegos.") : "."), false};
    return {};
}

std::string Help() {
    const std::string all = std::to_string(g_all), some = std::to_string(g_items.size());
    if (g_all == 0) return " ";    // A button that starts without a help line never gets one.
    if (g_items.size() != g_all) return some + Words(" of ", " sur ", " de ") + all + Words(" boards.", " plateaux.", " tableros.");
    return all + (g_over ? Words(" boards for these rules.", " plateaux pour ces règles.", " tableros para estas reglas.")
                         : Words(" boards by the Custom Street community.", " plateaux de la communauté Custom Street.", " tableros de la comunidad Custom Street."));
}

// Why there is no list, or nothing.
std::string Missing() {
    if (!g_items.empty()) return {};
    if (g_all == 0) return Site().loadingList() ? Words("Getting the list...", "Chargement de la liste...", "Cargando la lista...")
                                                : Site().listError() + " " + Words("Press OK to try again.", "OK pour réessayer.", "Pulsa OK para reintentar.");
    if (!g_text.empty()) return Words("No board has this in its name or its makers'.", "Aucun plateau ni auteur ne porte ce nom.", "Ningún tablero ni autor tiene ese nombre.");
    if (g_show == Show::Updates) return Words("All of your boards are up to date.", "Vos plateaux sont à jour.", "Tus tableros están al día.");
    return Words("You have not downloaded any boards yet.", "Vous n'avez pas encore téléchargé de plateau.", "Aún no has descargado ningún tablero.");
}

// ---- where everything is, in the units of fs_panel_art.h ----

constexpr Box kPanel{-280, 119, 280, 395}, kSearch{-266, 131, -17, 154}, kList{-266, 162, -25, 382}, kBar{-22, 162, -16.5f, 379}, kSide{-7, 162, 266, 379}, kPicture{-6, 163, 265, 262},
    kPrompt{73, 413.5f, 256, 438.5f};
constexpr std::array<Box, 2> kPills = {Box{-10, 131, 122, 154}, Box{130, 131, 266, 154}};
constexpr float kRowNext = 27.5f, kRowHigh = 24, kActionTop = 352, kActionBottom = 379, kOptionHigh = 22;

Box RowBox(int row) { return {kList.left, kList.top + kRowNext * static_cast<float>(row), kList.right, kList.top + kRowNext * static_cast<float>(row) + kRowHigh}; }
Box ActionBox(size_t i, size_t count) {    // the first is the widest
    constexpr float kGap = 6;
    const float parts = static_cast<float>(count) + 0.6f, one = (kSide.width() - kGap * static_cast<float>(count - 1)) / parts, first = one * 1.6f;
    const float left = i == 0 ? kSide.left : kSide.left + first + kGap + (one + kGap) * static_cast<float>(i - 1);
    return {left, kActionTop, left + (i == 0 ? first : one), kActionBottom};
}
size_t OptionCount() { return g_open == kShowPill ? Shows().size() : Sorts().size(); }
Box OptionBox(int i) {
    const Box& pill = kPills[static_cast<size_t>(g_open)];
    const float top = pill.bottom + 5 + (kOptionHigh + 3) * static_cast<float>(i);
    return {pill.left + 4, top, pill.right - 4, top + kOptionHigh};
}

// ---- what the player does ----

void Start(bool mine) {
    CustomBoards::Rescan();    // for the numbers of the boards that are here
    Site().refresh();
    g_text.clear();
    g_letters.hide();
    g_open = -1;
    g_focus = Focus::List;
    g_show = mine ? Show::Ready : Show::All;
    g_sort = g_over ? Sort::ReadyFirst : mine ? Sort::Name : Sort::Newest;
    g_selected.clear();
    g_row = g_first = g_rested = 0;
    g_sure.clear();
}

void OpenPill(int pill) {
    g_open = pill;
    g_focus = pill == kShowPill ? Focus::Show : Focus::Sort;
    if (pill == kShowPill) {
        const auto shows = Shows();
        g_option = static_cast<int>(std::ranges::find(shows, g_show) - shows.begin());
    } else {
        const auto sorts = Sorts();
        g_option = static_cast<int>(std::ranges::find(sorts, g_sort) - sorts.begin());
    }
}
void PickOption(int option) {
    if (g_open == kShowPill) g_show = Shows()[static_cast<size_t>(option)];
    else g_sort = Sorts()[static_cast<size_t>(option)];
    g_open = -1;
}

void Act(size_t which) {
    const Item* item = Selected();
    if (item == nullptr) return;
    const auto actions = Actions(*item);
    if (which >= actions.size()) return;
    g_action = which;
    actions[which].run();
}

void TryAgain() {
    if (g_all == 0 && !Site().loadingList()) Site().refresh(true);
}

void AddText(const std::string& typed) {
    for (size_t at = 0; at < typed.size(); ++at) {
        const char c = typed[at];
        if (c == '\b') {
            while (!g_text.empty() && (static_cast<unsigned char>(g_text.back()) & 0xC0u) == 0x80u) g_text.pop_back();
            if (!g_text.empty()) g_text.pop_back();
        } else if (static_cast<unsigned char>(c) >= ' ' && (c != ' ' || !g_text.empty())) {
            constexpr size_t kMost = 40;
            // A character of several bytes comes whole or not at all.
            size_t length = 1;
            while (at + length < typed.size() && (static_cast<unsigned char>(typed[at + length]) & 0xC0u) == 0x80u) ++length;
            if (g_text.size() + length <= kMost) g_text.append(typed, at, length);
            at += length - 1;
        }
    }
}

// Back within the browser. False when that leaves it.
bool Cancel() {
    if (g_open >= 0) {
        g_open = -1;
        return true;
    }
    if (g_focus != Focus::Actions) return false;
    g_focus = Focus::List;
    g_sure.clear();
    return true;
}

void Press(uint32_t pressed, int step) {
    const bool pad = FsInput::LastDevice() == FsInput::Device::Pad || FsInput::LastDevice() == FsInput::Device::Remote;
    const bool up = (pressed & kUp) != 0, down = (pressed & kDown) != 0, left = (pressed & kLeft) != 0, right = (pressed & kRight) != 0, ok = (pressed & kOk) != 0;
    if (g_open >= 0) {
        const int count = static_cast<int>(OptionCount());
        if (up) g_option = (g_option + count - 1) % count;
        if (down) g_option = (g_option + 1) % count;
        if (ok) PickOption(g_option);
        return;
    }
    // On a controller these are the shoulder buttons, on a keyboard they are letters here.
    if ((pressed & (kNext | kPrevious)) != 0) {
        g_focus = Focus::List;
        Select(g_row + ((pressed & kNext) != 0 ? kRows : -kRows));
    }
    switch (g_focus) {
    case Focus::Search:
        if (right) g_focus = Focus::Show;
        else if (ok && pad) g_letters.show();
        else if ((down || ok) && !g_items.empty()) g_focus = Focus::List;
        break;
    case Focus::Show:
    case Focus::Sort:
        if (left) g_focus = g_focus == Focus::Sort ? Focus::Show : Focus::Search;
        else if (right) g_focus = Focus::Sort;
        else if (ok) OpenPill(g_focus == Focus::Show ? kShowPill : kSortPill);
        else if (down && !g_items.empty()) g_focus = Focus::List;
        break;
    case Focus::List:
        if (g_items.empty()) {
            if (up) g_focus = Focus::Search;
            else if (ok) TryAgain();
        } else if (up) {
            if (g_row == 0) g_focus = Focus::Search;
            else Select(g_row - step);
        } else if (down) {
            Select(g_row + step);
        } else if (right || ok) {
            g_focus = Focus::Actions;
            g_action = 0;
        }
        break;
    case Focus::Actions: {
        const Item* item = Selected();
        const size_t count = item == nullptr ? 0 : Actions(*item).size();
        g_action = count == 0 ? 0 : std::min(g_action, count - 1);
        if (left && g_action == 0) Cancel();
        else if (left) --g_action, g_sure.clear();
        else if (right && g_action + 1 < count) ++g_action, g_sure.clear();
        else if (up) g_focus = Focus::Show, g_sure.clear();
        else if (ok) Act(g_action);
        break;
    }
    }
}

// Scrolls without going to another board, unless the selected one would leave the view.
void Scroll(int rows) {
    g_first = std::clamp(g_first + rows, 0, std::max(0, static_cast<int>(g_items.size()) - kRows));
    if (g_row < g_first || g_row >= g_first + kRows) Select(std::clamp(g_row, g_first, g_first + kRows - 1));
}

void Click(float x, float y) {
    if (g_open >= 0) {
        for (int i = 0; i < static_cast<int>(OptionCount()); ++i)
            if (OptionBox(i).has(x, y)) return PickOption(i);
        g_open = -1;
        return;
    }
    if (kSearch.has(x, y)) {
        g_focus = Focus::Search;
        return;
    }
    for (int i = 0; i < 2; ++i)
        if (kPills[static_cast<size_t>(i)].has(x, y)) return OpenPill(i);
    if (g_letters.open() && kSide.has(x, y)) return AddText(g_letters.click(kSide, x, y));
    if (g_items.empty()) return TryAgain();
    if (kList.has(x, y)) {
        const int row = static_cast<int>((y - kList.top) / kRowNext);
        if (row >= kRows || !RowBox(row).has(x, y) || g_first + row >= static_cast<int>(g_items.size())) return;
        g_focus = Focus::List;
        Select(g_first + row);
    } else if (x >= kBar.left - 3 && x < kBar.right + 3 && y >= kBar.top && y < kBar.bottom) {
        const float part = (y - kBar.top) / kBar.height();
        Scroll(static_cast<int>(part * static_cast<float>(g_items.size())) - kRows / 2 - g_first);
    } else if (const Item* item = Selected(); item != nullptr) {
        const size_t count = Actions(*item).size();
        for (size_t i = 0; i < count; ++i)
            if (ActionBox(i, count).has(x, y)) {
                g_focus = Focus::Actions;
                if (i != g_action) g_sure.clear();
                return Act(i);
            }
    }
}

// The mouse in the panel's units, while it is over the picture.
std::optional<std::pair<float, float>> Mouse() {
    const FsInput::Pointer pointer = FsInput::GetPointer();
    const auto picture = FsPictureText::Picture();
    if (!pointer.active || !pointer.inside || !picture) return std::nullopt;
    return std::pair{pointer.x * picture->halfWidth, (pointer.y + 1) * 240};
}

// ---- the picture ----

void DrawSide(ImDrawList& list, const FsPictureText::Area& p, const Item& item) {
    using FsPictureText::Side;
    using FsPictureText::Write;
    using FsPictureText::WriteLines;
    using FsPictureText::WriteParagraph;
    const float u = p.unit, most = (kPicture.width() - 4) * u, left = kPicture.left + 2;
    const ImVec2 from = p.at(kPicture.left, kPicture.top), to = p.at(kPicture.right, kPicture.bottom);
    list.AddRectFilled({from.x - 2 * u, from.y - 2 * u}, {to.x + 2 * u, to.y + 2 * u}, IM_COL32(22, 35, 63, 255), 6 * u);
    list.AddRectFilled(from, to, IM_COL32(29, 90, 140, 255), 5 * u);

    // The pictures and facts of the board: from the site, or from its folder here.
    const auto preview = Preview(item);
    static std::string looked;
    static std::optional<CustomBoards::Listed> own;
    if (!item.entry && std::exchange(looked, item.key) != item.key) own = CustomBoards::Look(item.map);
    const std::vector<boardfile::Board>* layouts = item.entry ? (preview && preview->ready ? &preview->layouts : nullptr) : own ? &own->layouts : nullptr;
    const ImVec2 middle{(from.x + to.x) / 2, (from.y + to.y) / 2};
    if (layouts != nullptr && !layouts->empty()) {
        const size_t shown = static_cast<size_t>(std::max(0, g_rested) / 90) % layouts->size();    // one after the other
        list.PushClipRect(from, to, true);
        boardeditor::drawPreview(&list, {from.x + 3 * u, from.y + 3 * u}, {to.x - 3 * u, to.y - 3 * u}, (*layouts)[shown]);
        list.PopClipRect();
        if (layouts->size() > 1)
            Write(list, p.at(kPicture.right - 6, kPicture.bottom - 16), 11 * u, FsPanelArt::kWhite, std::to_string(shown + 1) + "/" + std::to_string(layouts->size()), 60 * u, Side::Right, 0.3f * u);
    } else {
        const std::string text = !item.entry ? Words("One of the game's own boards", "Un plateau du jeu", "Un tablero del juego") : preview && !preview->error.empty() ? preview->error : "...";
        WriteLines(list, middle, 13 * u, FsPanelArt::kWhite, text, most * 0.8f, 0.2f * u);
    }
    list.AddRect(from, to, IM_COL32(223, 232, 255, 255), 5 * u, 0, 1.4f * u);

    Write(list, p.at(left, 266), 16 * u, FsPanelArt::kInk, item.name, most, Side::Left, 0.4f * u);
    const boardfile::BoardSettings* settings = item.entry ? (preview && preview->ready && preview->settings ? &*preview->settings : nullptr) : own ? &own->settings : nullptr;
    std::string facts = item.easy ? Name(Show::Easy) : Name(Show::Standard);
    if (settings != nullptr) facts += Words(", target ", ", objectif ", ", objetivo ") + std::to_string(settings->targetAmount) + "G";
    Write(list, p.at(left, 285), 12 * u, FsPanelArt::kSoft, item.by.empty() ? facts : Words("By ", "Par ", "De ") + item.by, most, Side::Left, 0.15f * u);
    if (!item.by.empty()) Write(list, p.at(left, 300), 12 * u, FsPanelArt::kSoft, facts, most, Side::Left, 0.15f * u);
    const auto [note, bad] = Note(item);
    if (item.entry) WriteParagraph(list, p.at(left, 315), 11.5f * u, FsPanelArt::kInk, OneLine(item.entry->description), most, note.empty() ? 2 : 1, 0.1f * u);
    if (!note.empty()) Write(list, p.at(left, 331), 11.5f * u, bad ? FsPanelArt::kWarn : FsPanelArt::kSoft, note, most, Side::Left, 0.1f * u);

    const auto actions = Actions(item);
    for (size_t i = 0; i < actions.size(); ++i)
        FsPanelArt::Go(list, p, ActionBox(i, actions.size()), actions[i].text, actions[i].extra, g_focus == Focus::Actions && std::min(g_action, actions.size() - 1) == i);
}

void DrawPanel(ImDrawList& list, const FsPictureText::Area& p) {
    const float u = p.unit;
    if (g_over) {    // the game's help line speaks of the board below the panel
        list.AddRectFilled(p.at(-p.halfWidth, 84), p.at(p.halfWidth, 113.6f), IM_COL32(34, 40, 56, 255));
        FsPictureText::Write(list, p.at(-255, 88), 17.5f * u, FsPanelArt::kWhite, Help(), 500 * u, FsPictureText::Side::Left, 0.4f * u);
    }
    FsPanelArt::Frame(list, p, kPanel);
    FsPanelArt::SearchBox(list, p, kSearch, g_text, Words("Click here or just type to search", "Tapez pour chercher", "Escribe para buscar"), g_focus == Focus::Search);
    FsPanelArt::Pill(list, p, kPills[kShowPill], Name(g_show), g_show != Show::All, g_focus == Focus::Show && g_open < 0, true);
    FsPanelArt::Pill(list, p, kPills[kSortPill], Name(g_sort), false, g_focus == Focus::Sort && g_open < 0, true);

    if (g_items.empty()) {
        const float width = g_letters.open() ? kList.width() : kPanel.width() - 80, middle = g_letters.open() ? (kList.left + kList.right) / 2 : 0;
        FsPictureText::WriteLines(list, p.at(middle, 270), 16 * u, FsPanelArt::kInk, Missing(), width * u, 0.3f * u);
    }
    for (int i = 0; i < kRows && g_first + i < static_cast<int>(g_items.size()); ++i) {
        const Item& item = g_items[static_cast<size_t>(g_first + i)];
        const std::string mark = item.update ? Words("Update", "Mise à jour", "Actualizar") : !item.have ? "" : g_over ? Words("Ready", "Prêt", "Listo") : Words("Downloaded", "Téléchargé", "Descargado");
        const Box box = RowBox(i);
        FsPanelArt::Row(list, p, box, item.name, mark, g_first + i == g_row);
        if (g_first + i == g_row && g_focus == Focus::List && !g_letters.open())
            list.AddRect(p.at(box.left - 2, box.top - 2), p.at(box.right + 2, box.bottom + 2), IM_COL32(255, 255, 255, 235), 2 * u, 0, 1.8f * u);
    }
    FsPanelArt::ScrollBar(list, p, kBar, static_cast<size_t>(g_first), kRows, g_items.size());
    if (g_letters.open()) {
        g_letters.draw(list, p, kSide);
        FsPictureText::WriteParagraph(list, p.at(kSide.left, kSide.top + FsLetters::kHeight + 14), 13 * u, FsPanelArt::kInk,
                                      Words("The list follows each letter. Choose Done to go to the boards.", "La liste suit chaque lettre. Terminé mène aux plateaux.",
                                            "La lista sigue cada letra. Elige Listo para ir a los tableros."), kSide.width() * u, 3, 0.15f * u);
    } else if (const Item* item = Selected(); item != nullptr) {
        DrawSide(list, p, *item);
    }
    if (g_open < 0) return;
    const Box& pill = kPills[static_cast<size_t>(g_open)];
    const int count = static_cast<int>(OptionCount());
    const float bottom = OptionBox(count - 1).bottom + 4;
    list.AddRectFilled(p.at(pill.left, pill.bottom + 1), p.at(pill.right, bottom), IM_COL32(24, 36, 70, 245), 8 * u);
    list.AddRect(p.at(pill.left, pill.bottom + 1), p.at(pill.right, bottom), IM_COL32(157, 180, 220, 255), 8 * u, 0, 1.2f * u);
    for (int i = 0; i < count; ++i) {
        const bool holds = g_open == kShowPill ? Shows()[static_cast<size_t>(i)] == g_show : Sorts()[static_cast<size_t>(i)] == g_sort;
        FsPanelArt::Pill(list, p, OptionBox(i), g_open == kShowPill ? Name(Shows()[static_cast<size_t>(i)]) : Name(Sorts()[static_cast<size_t>(i)]), holds, i == g_option);
    }
}

const FsGameMenu::Screen& Screen() {
    static const FsGameMenu::Screen screen{
        .title = [] { return Words("Find a board", "Trouver un plateau", "Buscar un tablero"); },
        .buttons = [] { return std::vector<Button>{{"", Help(), {}}}; },
        .parent = &FsOwnScreens::Boards(),
        .each = [] {
            g_screen = 4;
            static std::string help;
            if (std::string now = Help(); now != help) {
                help = std::move(now);
                Refresh();
            }
        },
        .icon = 3,
        .lower = 1000};
    return screen;
}
} // namespace BoardBrowser
using namespace BoardBrowser;

void Open(bool mine) {
    g_over = false;
    Start(mine);
    FsGameMenu::Open(BoardBrowser::Screen());
}

void OpenOverGameList() {
    if (g_gameList == 0 || g_over) return;
    g_over = true;
    Start(false);
}
bool CoversGameList() { return g_over; }

uint32_t AtGameList(bool easy, const std::function<std::vector<Listed>()>& boards) {
    static unsigned version = 0;
    if (!g_over) {
        g_listed.clear();
    } else if (g_listed.empty() || version != FsDownloads::BoardsVersion()) {
        version = FsDownloads::BoardsVersion();
        g_listed = boards();
        ++g_listedChanged;
    }
    g_easy = easy;
    g_gameList = 4;
    const uint32_t picked = std::exchange(g_picked, 0);
    if (picked != 0) g_over = false;
    return picked;
}

void TakeButtons(uint32_t& hold, uint32_t& other) {
    static uint32_t before = 0, swallowed = 0;
    static int frames = 0;
    const uint32_t now = hold | other;
    static bool wasOpen = false;
    swallowed &= now;
    // What was pressed for the browser isn't for the game below, also when the browser has closed meanwhile.
    const auto keep = [&](uint32_t passes) {
        hold &= passes & ~swallowed;
        other &= passes & ~swallowed;
        before = now;
    };
    if (g_screen > 0) --g_screen;
    if (g_gameList > 0 && --g_gameList == 0) g_over = false;
    if (std::exchange(wasOpen, IsOpen()) && !IsOpen()) swallowed = now;
    if (!IsOpen()) {
        if (g_gameList > 0) {
            bool open = (now & ~before & kPrevious) != 0;
            if (const auto mouse = Mouse(); mouse && kPrompt.has(mouse->first, mouse->second)) {
                FsInput::SetOver(FsInput::Over::Nothing);
                open |= FsInput::TakeClick();
            }
            if (open) {
                swallowed |= now;
                OpenOverGameList();
            }
        }
        return keep(~0u);
    }
    ++g_rested;
    const std::string typed = FsInput::TakeText(true);
    if (!typed.empty()) {
        g_open = -1;
        g_letters.hide();
        AddText(typed);
        if (g_focus != Focus::Search) g_focus = Focus::List;
    }

    constexpr uint32_t kWays = kUp | kDown | kLeft | kRight;
    constexpr int kFirst = 18, kThen = 5, kFast = 90;    // frames until a button that is held counts again, as in the other screens
    frames = now != 0 && now == before ? frames + 1 : 0;
    const bool again = frames >= kFirst && (frames - kFirst) % kThen == 0;
    const uint32_t pressed = ((now & ~before) | (again ? now & kWays : 0)) & ~swallowed;
    if (g_letters.open()) {
        swallowed |= pressed & kCancel;
        AddText(g_letters.press(pressed));
        if (!g_letters.open()) g_focus = g_items.empty() ? Focus::Search : Focus::List;
    } else if ((pressed & kCancel) != 0) {
        if (Cancel()) {
            swallowed |= kCancel;
        } else if (g_over) {
            g_over = false;
            swallowed |= kCancel;
        }
    } else if (pressed != 0) {
        Press(pressed, frames >= kFast ? 4 : 1);
    }

    Scroll(-3 * FsInput::TakeWheel());
    if (const auto mouse = Mouse()) {
        const auto [x, y] = *mouse;
        if (g_open >= 0 || kPanel.has(x, y) || (g_over && y < kPanel.bottom)) {
            FsInput::SetOver(FsInput::Over::Nothing);
            if (FsInput::TakeClick()) Click(x, y);
        }
    }
    Follow();
    keep(g_over || g_screen == 0 ? 0 : kCancel);
}

void BetweenFrames() {
    if (IsOpen() || g_gameList > 0) FsPictureText::NeedFont();
}

void Draw() {
    if (!IsOpen() && g_gameList == 0) return;
    const auto picture = FsPictureText::Picture();
    if (!picture) return;
    if (IsOpen()) return DrawPanel(*ImGui::GetBackgroundDrawList(), *picture);
    const FsInput::Hint hint = FsInput::HintFor(kPrevious);
    const bool pad = FsInput::LastDevice() == FsInput::Device::Pad;
    FsPanelArt::Prompt(*ImGui::GetBackgroundDrawList(), *picture, kPrompt, pad ? hint.pad : hint.key, Words("Find a board", "Trouver un plateau", "Buscar tablero"), false);
}

} // namespace FsBoardBrowser
