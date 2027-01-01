#include "fs_online_listing.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <vector>

#include <toml.hpp>

#include "custom_boards.h"
#include "fs_game_menu_parts.h"
#include "fs_list_panel.h"
#include "fs_mods.h"
#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_own_screens.h"
#include "fs_privacy.h"
#include "fs_turn_limit.h"
#include "matchsetup/setup.h"
#include "netplay/protocol.h"
#include "runtime_config.h"

namespace OnlineListing {
using namespace FsGameMenu;
using parts::g_typing;
using netplay::BoardKind;
using OnlineRoom::InList;
namespace {

// What the form says. The title and the description are kept in Config.toml.
bool g_public = false;
std::optional<std::string> g_title, g_description;
BoardKind g_boardKind = BoardKind::Undecided;
std::string g_board;
bool g_setSeconds = false;    // the time limit is ours, not the player's

std::string Kept(const char* key) {
    try {
        return toml::find_or(toml::parse(RuntimeConfigFile::ResolveConfigPath()), "online", key, std::string());
    } catch (const std::exception&) {
        return {};    // no settings yet, or a broken file, which other code reports
    }
}
std::string Title() {
    if (!g_title) g_title = Kept("title");
    if (g_title->find_first_not_of(' ') != std::string::npos) return *g_title;
    const std::string name = OnlineRoom::Name();
    return Words((name + "'s room").c_str(), ("Salle de " + name).c_str(), ("Sala de " + name).c_str());
}
std::string Description() {
    if (!g_description) g_description = Kept("description");
    return g_description->find_first_not_of(' ') == std::string::npos ? std::string() : *g_description;
}

// At most so many bytes, without half a letter at the end or anything that ends a line.
std::string Fit(std::string text, size_t most) {
    std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
    if (text.size() <= most) return text;
    while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0) == 0x80) --most;
    return text.substr(0, most);
}

int ModsOn() {
    const auto mods = FsMods::List();
    return static_cast<int>(std::ranges::count_if(mods, [](const FsMods::Listed& mod) {
        // Files of the disc stay as they were when the game started.
        return mod.state == FsMods::Listed::State::On || (mod.files && mod.chosenOff == mod.restart);
    }));
}

void Apply() {
    if (!g_public) return OnlineRoom::ShowInList(std::nullopt);
    netplay::Listing listing{Fit(Title(), netplay::kMaxTitle), Fit(Description(), netplay::kMaxDescription), g_boardKind, Fit(g_board, netplay::kMaxBoardName),
                             static_cast<uint8_t>(std::min(ModsOn(), 255)), static_cast<uint16_t>(OnlineRoom::MoveSeconds())};
    if (!netplay::isValidListing(listing)) listing.board.clear();    // a custom board can have any name
    OnlineRoom::ShowInList(listing);
}

void SetPublic(bool open) {
    g_public = open;
    if (open && OnlineRoom::MoveSeconds() == 0) {
        OnlineRoom::SetMoveSeconds(OnlineTimer::kInPublic);
        g_setSeconds = true;
    } else if (!open && g_setSeconds) {
        OnlineRoom::SetMoveSeconds(0);
        g_setSeconds = false;
    }
}

int TimeLimitAt() { return static_cast<int>(std::ranges::find(OnlineTimer::kChoices, OnlineRoom::MoveSeconds()) - OnlineTimer::kChoices.begin()); }

void AddExtraTime(std::vector<Button>& all) {
    const auto at = [](const auto& choices, int now) { return static_cast<int>(std::ranges::find(choices, now) - choices.begin()); };
    std::vector<std::string> seconds, every;
    for (const int each : OnlineTimer::kExtraChoices) seconds.push_back(OnlineTimer::LimitText(each));
    for (const int each : OnlineTimer::kEveryChoices) every.push_back(std::to_string(each));
    all.push_back(Choice(Words("Extra time", "Temps en plus", "Tiempo extra"),
                         Words("Added by itself when a player's time runs out. Everyone starts with one.", "Ajouté tout seul quand le temps est écoulé. Chacun en a un au début.",
                               "Se añade solo al acabarse el tiempo. Cada uno empieza con uno."),
                         seconds, at(OnlineTimer::kExtraChoices, OnlineRoom::ExtraSeconds()),
                         [](int to) { OnlineRoom::SetExtraTime(OnlineTimer::kExtraChoices[static_cast<std::size_t>(to)], OnlineRoom::ExtraEvery()); }));
    if (OnlineRoom::ExtraSeconds() == 0) return;
    all.push_back(Choice(Words("Turns to earn it", "Tours pour l'avoir", "Turnos para ganarlo"),
                         Words("After this many turns a player gets another one, and can save up to 3.", "Après ce nombre de tours, un joueur en reçoit un autre, 3 au plus.",
                               "Tras estos turnos, un jugador recibe otro, hasta 3."),
                         every, at(OnlineTimer::kEveryChoices, OnlineRoom::ExtraEvery()),
                         [](int to) { OnlineRoom::SetExtraTime(OnlineRoom::ExtraSeconds(), OnlineTimer::kEveryChoices[static_cast<std::size_t>(to)]); }));
}

bool InRoom() { return OnlineRoom::Where() == OnlineRoom::State::Open && OnlineRoom::IsHost(); }

void Finish() {
    if (InRoom()) {
        Apply();
        BackTo(OnlineMenu::Lobby());
    } else {
        OnlineRoom::Host();
        Apply();
        OnlineMenu::OpenLobby(OnlineMenu::Main());
    }
}

// The letters that the game's font has, without those that its texts use as marks.
char32_t Letter(char32_t c) {
    static const std::u32string without = U"<>{}%\\ãåðøýþÃÅÐØÝÞ";
    const bool known = (c >= 0x20 && c < 0x7F) || (c >= 0xC0 && c <= 0xFF && c != 0xD7 && c != 0xF7) || c == U'¿' || c == U'¡';
    return known && without.find(c) == std::u32string::npos ? c : 0;
}

void Keep(const char* key, const std::string& text) { RuntimeConfigFile::WriteSetting("online", key, RuntimeConfigFile::FormatString(text)); }

std::string Everybody() {
    return Words("Everybody can read this, so nothing personal, please.", "Tout le monde peut lire ceci : rien de personnel.", "Todos pueden leer esto: nada personal, por favor.");
}

Field& TitleField() {
    static Field field{.most = netplay::kMaxTitle / 2,    // a letter can take two bytes
                       .take = Letter, .done = [] { Keep("title", *(g_title = field.text)); }};
    return field;
}
Field& DescriptionField() {
    static Field field{.most = 60, .take = Letter, .done = [] { Keep("description", *(g_description = field.text)); }};
    return field;
}

std::string Undecided() { return Words("not decided", "à choisir", "por decidir"); }

std::vector<FsListPanel::Entry> BoardLines(int tab) {
    std::vector<FsListPanel::Entry> lines;
    const auto add = [&](BoardKind kind, const std::string& key, const std::string& name) {
        const bool chosen = kind == g_boardKind && name == g_board;
        lines.push_back({.key = key,
                         .name = name.empty() ? Undecided() : name,
                         .mark = chosen ? Words("Chosen", "Choisi", "Elegido") : std::string(),
                         .texts = {{"", Words("The list of rooms shows this board. You still choose the real one before the match.", "La liste des salles montre ce plateau. Vous choisissez le vrai avant la partie.",
                                              "La lista de salas muestra este tablero. El de verdad lo eliges antes de la partida.")}},
                         .actions = {{Words("Choose", "Choisir", "Elegir"), [kind, name] {
                                          g_boardKind = kind;
                                          g_board = name;
                                          Back();
                                      }}}});
    };
    if (tab == 0) {
        add(BoardKind::Undecided, "", "");
        for (const std::string& name : matchsetup::boardNames()) add(BoardKind::Original, name, name);
    } else {
        for (const CustomBoards::Choice& board : CustomBoards::Choices()) add(BoardKind::Custom, std::to_string(board.map), board.name.empty() ? "Custom board" : board.name);
    }
    return lines;
}

const Screen& Boards() {
    static const FsListPanel::List list{
        .tabs = [] { return std::vector<std::string>{Words("Original", "Originaux", "Originales"), Words("Custom", "Personnalisés", "Propios")}; },
        .entries = BoardLines,
        .empty = [](int) { return Words("You have no custom boards.", "Vous n'avez pas de plateau personnalisé.", "No tienes tableros propios."); }};
    static const Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Which board?", "Quel plateau ?", "¿Qué tablero?"); }, .parent = &Form(), .icon = 3});
    return screen;
}

// The screen under "Suit Yourself", with the way back to here.
const Screen& Mods() {
    static const Screen screen = [] {
        Screen own = FsOwnScreens::Mods();
        own.parent = &Form();
        return own;
    }();
    return screen;
}

// ---- the players ----

uint8_t g_player = 0;
std::string g_playerName;
bool StillThere() { return InRoom() && OnlineRoom::Players()[g_player] == g_playerName; }

void AskToRemove() {
    const std::string text = OnlineRoom::CanBan()
        ? g_playerName + Words(" will leave the room and can't come back. That goes for everyone on the same home network. Remove them?",
                               " quittera la salle sans pouvoir revenir, comme tous ceux du même réseau. Continuer ?",
                               " saldrá de la sala y no podrá volver, ni nadie de su misma red. ¿Continuar?")
        : g_playerName + Words(" will leave the room. Remove them?", " quittera la salle. Continuer ?", " saldrá de la sala. ¿Continuar?");
    Ask(text, [](bool yes) {
        if (!yes) return;
        if (StillThere()) OnlineRoom::Ban(g_player);
        Back();
    });
}

const Screen& Player() {
    static const Screen screen{
        .title = [] { return g_playerName; },
        .buttons = [] {
            return std::vector<Button>{{Words("Remove from the room", "Exclure de la salle", "Expulsar de la sala"),
                                        Words("They can't come back to this room.", "Cette personne ne pourra pas revenir.", "No podrá volver a esta sala."), AskToRemove}};
        },
        .parent = &Players(),
        .each = [] { if (!StillThere()) Back(); },
        .icon = 12};
    return screen;
}
} // namespace

std::string TimeLimit() { return OnlineTimer::LimitText(OnlineRoom::MoveSeconds()); }

void StartForm() {
    SetPublic(false);
    g_boardKind = BoardKind::Undecided;
    g_board.clear();
}

const Screen& Form() {
    static const Screen screen{
        .title = [] { return InRoom() ? Words("Change the room", "Modifier la salle", "Cambiar la sala") : Words("Make a room", "Créer une salle", "Crear una sala"); },
        .buttons = [] {
            std::vector<Button> all;
            all.push_back(Choice(Words("Who can join", "Qui peut entrer", "Quién entra"),
                                 g_public ? Words("Strangers see the title, description, board, mods and names.", "Tous voient le titre, la description, le plateau, les mods, les noms.",
                                                  "Todos ven el título, la descripción, el tablero, los mods y los nombres.")
                                          : Words("Only who types your code. A public room is in the list too.", "Ceux qui ont votre code. Une salle publique est aussi dans la liste.",
                                                  "Quien tenga tu código. Una sala pública está también en la lista."),
                                 {Words("Friends", "Amis", "Amigos"), Words("Anyone", "Tous", "Cualquiera")}, g_public ? 1 : 0, [](int to) { SetPublic(to == 1); }));
            if (!InRoom() || OnlineWatch::Possible()) all.push_back(WhoMayWatch());
            std::vector<std::string> limits;
            for (const int seconds : OnlineTimer::kChoices) limits.push_back(OnlineTimer::LimitText(seconds));
            all.push_back(Choice(Words("Time for a turn", "Temps par tour", "Tiempo por turno"),
                                 Words("When a player's time runs out, the computer finishes that turn.", "Le temps écoulé, l'ordinateur finit le tour du joueur.",
                                       "Al acabarse el tiempo, el ordenador termina ese turno."),
                                 limits, TimeLimitAt(), [](int to) {
                                     OnlineRoom::SetMoveSeconds(OnlineTimer::kChoices[static_cast<std::size_t>(to)]);
                                     g_setSeconds = false;
                                 }));
            if (OnlineRoom::MoveSeconds() != 0) AddExtraTime(all);
            if (g_public) {
                const std::string title = Title(), text = Description();    // which read the last ones
                if (g_typing != &TitleField()) TitleField().text = *g_title;    // Empty for "Player's room", so that nobody has to delete it first.
                if (g_typing != &DescriptionField()) DescriptionField().text = text;
                all.push_back(Typed(Words("Title", "Titre", "Título"), Everybody(), title, TitleField()));
                all.push_back(Typed(Words("Description", "Description", "Descripción"),
                                    g_typing == &DescriptionField() ? Everybody() : Words("What kind of game it is, or for how long you play.", "Quel genre de partie, ou combien de temps vous jouez.", "Qué tipo de partida es, o cuánto tiempo juegas."),
                                    text.empty() ? Words("None", "Aucune", "No") : text, DescriptionField()));
                all.push_back(Link(Words("Board", "Plateau", "Tablero"), Words("Only for the list. You choose the match later.", "Seulement pour la liste. Vous choisirez la partie plus tard.", "Solo para la lista. La partida se elige después."),
                                   g_board.empty() ? Undecided() : g_board, [] { Open(Boards()); }));
            }
            all.push_back({InRoom() ? Words("Done", "Terminé", "Listo") : Words("Open the room", "Ouvrir la salle", "Abrir la sala"),
                           g_public ? Words("Anyone can find the room and walk in.", "Tout le monde peut trouver la salle et entrer.", "Cualquiera puede encontrar la sala y entrar.")
                                    : Words("Only friends who type your code can join.", "Seuls les amis qui tapent votre code peuvent entrer.", "Solo entran amigos que escriban tu código."),
                           Finish});
            const int mods = ModsOn();
            all.push_back({"Mods: " + (mods == 0 ? Words("none", "aucun", "no") : std::to_string(mods)), Words("Choose the mods that this room plays with.", "Choisissez les mods de cette salle.", "Elige los mods de esta sala."),
                           [] { Open(Mods()); }});
            return all;
        },
        .each = [] {
            static bool inRoom = false;    // the room can close while its form is open
            if ((std::exchange(inRoom, InRoom()) && !InRoom()) || !FsPrivacy::Accepted()) BackTo(OnlineMenu::Main());
        },
        .back = [] {
            if (InRoom()) Finish();
            else BackTo(OnlineMenu::Main());
        },
        .icon = 3,
        .panel = true,
        .slots = 6};
    return screen;
}

Button WhoMayWatch() {
    using netplay::Watching;
    static constexpr std::array kWho{Watching::Nobody, Watching::Ask, Watching::OwnCode, Watching::RoomCode};
    return Choice(Words("Who may watch", "Qui peut regarder", "Quién puede mirar"),
                  Words("Watchers see the match in their own game, without a seat.", "Ils voient la partie dans leur propre jeu, sans jouer.", "Ven la partida en su propio juego, sin jugar."),
                  {Words("Nobody", "Personne", "Nadie"), Words("Ask me", "Demander", "Preguntar"), Words("Second code", "Autre code", "Otro código"), Words("Anyone", "Tous", "Todos")},
                  static_cast<int>(std::ranges::find(kWho, OnlineWatch::Allowed()) - kWho.begin()), [](int to) {
                      OnlineWatch::Allow(kWho[static_cast<size_t>(to)]);
                      OnlineRoom::Changed();
                  });
}

std::string Status() {
    switch (OnlineRoom::Listed()) {
    case InList::Private: return Words("Private: only the code leads here.", "Privée : seul le code mène ici.", "Privada: solo se entra con el código.");
    case InList::Asking: return Words("Public. On its way to the list.", "Publique. Bientôt dans la liste.", "Pública. De camino a la lista.");
    case InList::Yes: return Words("Public: others can find it in the list.", "Publique : visible dans la liste.", "Pública: los demás la ven en la lista.");
    case InList::Refused: break;
    }
    return Words("Not in the list. The code still works.", "Absente de la liste. Le code marche toujours.", "No está en la lista. El código sigue valiendo.");
}

void ShowRefusal() {
    static bool told = false;
    if (OnlineRoom::Listed() != InList::Refused) {
        told = false;
        return;
    }
    if (std::exchange(told, true)) return;
    const std::string code = Words(" Friends can still join with the code.", " Vos amis peuvent toujours entrer avec le code.", " Tus amigos aún pueden entrar con el código.");
    switch (OnlineRoom::WhyRefused()) {
    case netplay::ListState::BadWords:
        return Say(Words("The list allows no rude words and no contact details. Check the title, description, board and your name.",
                         "La liste refuse les gros mots et les coordonnées. Vérifiez le titre, la description, le plateau et votre nom.",
                         "La lista no admite palabrotas ni datos de contacto. Revisa el título, la descripción, el tablero y tu nombre.") + code);
    case netplay::ListState::ListFull: return Say(Words("The list of rooms is full right now.", "La liste des salles est pleine pour le moment.", "La lista de salas está llena ahora mismo.") + code);
    case netplay::ListState::TooManyRooms:
        return Say(Words("Your network already has two rooms in the list.", "Votre réseau a déjà deux salles dans la liste.", "Tu red ya tiene dos salas en la lista.") + code);
    default: return Say(Words("This server has no list of rooms.", "Ce serveur n'a pas de liste de salles.", "Este servidor no tiene lista de salas.") + code);
    }
}

const Screen& Players() {
    static const Screen screen{
        .title = [] { return Words("Players", "Joueurs", "Jugadores"); },
        .buttons = [] {
            std::vector<Button> all;
            const auto& players = OnlineRoom::Players();
            for (uint8_t i = 0; i < players.size(); ++i) {
                if (players[i].empty()) continue;
                const bool self = i == OnlineRoom::Self();
                all.push_back({players[i] + (self ? Words(" (you)", " (vous)", " (tú)") : ""), "", [i, self, name = players[i]] {
                                   if (self) return;
                                   g_player = i;
                                   g_playerName = name;
                                   Open(Player());
                               }});
            }
            return all;
        },
        .parent = &OnlineMenu::Lobby(),
        .each = [] {
            static uint32_t seen = 0;
            if (!InRoom()) Back();
            else if (std::exchange(seen, OnlineRoom::Changes()) != OnlineRoom::Changes()) Refresh();
        },
        .icon = 11};
    return screen;
}

} // namespace OnlineListing
