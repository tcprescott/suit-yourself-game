// The screens behind "Play Online" in the main menu. The match itself is set up in Free Play, as always: the players of
// the room take the places of the computer's.
#include "fs_online_menu.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>
#include <vector>

#include "fs_input.h"
#include "fs_invitation.h"
#include "fs_online_listing.h"
#include "fs_online_room.h"
#include "fs_online_watch.h"
#include "fs_own_screens.h"
#include "fs_privacy.h"
#include "fs_quick_chat.h"
#include "fs_room_browser.h"
#include "fs_server_screen.h"

namespace OnlineMenu {
using namespace FsGameMenu;
namespace {

constexpr uint32_t kPlayers = 0x1E;    // where Free Play begins: how many people play

const Screen* g_from = nullptr;    // where the lobby leads back to: Main, or the list of rooms
const Screen& From() { return g_from == nullptr ? Main() : *g_from; }

// What the relay said when it closed the room, in English: FsOnline::Describe().
void ShowProblem(bool leave) {
    const std::string problem = OnlineRoom::TakeProblem();
    const bool hostIsNewer = OnlineRoom::TakeHostIsNewer();
    if (const std::string room = OnlineRoom::TakeWatchable(); !problem.empty() && !room.empty()) {
        Ask(Words("You can't join this room now: its match has begun, or it is full. Would you like to watch?",
                  "Vous ne pouvez pas entrer dans cette salle : la partie a commencé ou elle est pleine. Voulez-vous regarder ?",
                  "No puedes entrar en esta sala: la partida ha empezado o está llena. ¿Quieres mirar?"),
            [room, leave](bool yes) {
                if (yes) {
                    OnlineRoom::Watch(room);
                    if (!leave) Open(Lobby());
                } else if (leave) Back();
            });
        return;
    }
    if (problem.empty()) return;
    const auto then = [leave] { if (leave) BackTo(From()); };
    if (hostIsNewer) FsOwnScreens::OfferUpdate(problem, then);
    else Say(problem, then);
}

void RefreshWhenChanged() {
    static uint32_t seen = 0;
    if (seen == OnlineRoom::Changes()) return;
    seen = OnlineRoom::Changes();
    Refresh();
}

std::string Names() {
    std::string all;
    for (const std::string& name : OnlineRoom::Players())
        if (!name.empty()) all += (all.empty() ? "" : ", ") + name;
    return all;
}

using netplay::Watching;
// Whoever would like to watch waits for an answer, so it is asked at once, whatever the host is choosing.
void AskAboutWatchers() {
    const auto asking = OnlineWatch::Asking();
    if (asking.empty() || Speaks() || OnlineWatch::Insists()) return;
    Ask(asking.front().name + Words(" would like to watch. Let them in?", " aimerait regarder. Accepter ?", " quiere mirar. ¿Aceptar?"),
        [who = asking.front()](bool yes) { yes ? OnlineWatch::LetIn(who) : OnlineWatch::SendAway(who); });
}

// Who watches, for the host: one button for each, to send them away.
const Screen& WatchersScreen() {
    static const Screen screen{
        .title = [] { return Words("Who watches", "Qui regarde", "Quién mira"); },
        .buttons = [] {
            std::vector<Button> all;
            for (const auto& one : OnlineWatch::Watchers())
                all.push_back({one.name, Words("Send away. From then on you are asked before anybody comes in.", "Renvoyer. Ensuite, on vous demandera avant que quelqu'un entre.", "Expulsar. Después se te preguntará antes de que entre alguien."), [one] {
                    Ask(Words("Send away ", "Renvoyer ", "¿Expulsar a ") + one.name + Words("?", " ?", "?"), [one](bool yes) { if (yes) OnlineWatch::SendAway(one); });
                }});
            all.push_back({Words("Back", "Retour", "Volver"), "", [] { Back(); }});
            return all;
        },
        .parent = &Lobby(),
        .each = [] {
            if (OnlineRoom::Where() == OnlineRoom::State::None) Back();
            else RefreshWhenChanged();
        }};
    return screen;
}

void AskToLeave() {
    Ask(OnlineRoom::IsHost() ? Words("Close the room for everyone?", "Fermer la salle pour tout le monde ?", "¿Cerrar la sala para todos?")
                             : Words("Leave the room?", "Quitter la salle ?", "¿Salir de la sala?"),
        [](bool yes) {
            if (!yes) return;
            OnlineWatch::Stop();
            OnlineRoom::Leave();
            BackTo(From());
        });
}

const Screen& QuickChatInLobby() {
    static const Screen screen{.title = QuickChat::ScreenTitle, .buttons = QuickChat::ScreenButtons, .parent = &Lobby(), .each = [] {
        if (OnlineRoom::Where() == OnlineRoom::State::None) ShowProblem(true);
        RefreshWhenChanged();
    }};
    return screen;
}

} // namespace

char32_t NameLetter(char32_t c) { return c >= 0x20 && c < 0x7F && std::string("<>{}%\\").find(static_cast<char>(c)) == std::string::npos ? c : 0; }

void OpenLobby(const Screen& from) {
    g_from = &from;
    Open(Lobby());
}

const Screen& Lobby() {
    static const Screen screen{
        .title = [] {
            if (OnlineRoom::AsksToWatch()) return Words("Asking the host...", "Demande à l'hôte...", "Preguntando al anfitrión...");
            if (OnlineRoom::Where() != OnlineRoom::State::Open) return Words("Connecting...", "Connexion...", "Conectando...");
            if (OnlineRoom::Code().empty()) return Words("Public room", "Salle publique", "Sala pública");    // found in the list
            return Words("Room ", "Salle ", "Sala ") + OnlineRoom::Code();
        },
        .buttons = [] {
            std::vector<Button> all;
            const std::string match = Words("Match", "Partie", "Partida");
            if (OnlineRoom::Where() != OnlineRoom::State::Open) {
                all.push_back(Info(Words("Room", "Salle", "Sala"), "", OnlineRoom::AsksToWatch() ? Words("Asking the host...", "Demande à l'hôte...", "Preguntando al anfitrión...")
                                                                                                 : Words("Connecting...", "Connexion...", "Conectando...")));
                all.push_back({Words("Cancel", "Annuler", "Cancelar"), "", [] { OnlineRoom::Leave(); BackTo(From()); }});
                return all;
            }
            const bool host = OnlineRoom::IsHost(), watching = OnlineRoom::IsWatching();
            const auto code = [](std::string label, std::string help, const std::string& text) {
                return Link(std::move(label), std::move(help), text + "   " + Words("Copy", "Copier", "Copiar"), [text] {
                    FsInput::CopyText(text);
                    Say(Words("Copied: ", "Copié : ", "Copiado: ") + text);
                });
            };
            if (const std::string link = host ? FsInvitation::LinkTo(OnlineRoom::Code()) : ""; !link.empty())
                all.push_back(Link(Words("Code", "Code", "Código"), Words("Copies a link for your friends. It opens this room in their game.", "Copie un lien pour vos amis. Il ouvre cette salle dans leur jeu.", "Copia un enlace para tus amigos. Abre esta sala en su juego."),
                                   OnlineRoom::Code() + "   " + Words("Copy link", "Copier le lien", "Copiar enlace"), [link] {
                    FsInput::CopyText(link);
                    Say(Words("The link is copied. Paste it in a chat\nwith your friends.", "Le lien est copié. Collez-le dans une\ndiscussion avec vos amis.", "El enlace está copiado. Pégalo en un chat\ncon tus amigos."));
                }));
            else if (host)
                all.push_back(code(Words("Code", "Code", "Código"), Words("Copies it, to paste in a chat with your friends.", "Le copie, pour le coller dans une discussion.", "Lo copia, para pegarlo en un chat con tus amigos."), OnlineRoom::Code()));
            else if (watching)
                all.push_back(Info(match, Words("You will watch the match as soon as the host starts it.", "Vous verrez la partie dès que l'hôte la commencera.", "Verás la partida en cuanto el anfitrión la empiece."),
                                   Words("Waiting for the match", "En attente de la partie", "Esperando la partida")));
            else
                all.push_back(Info(match, Words("It starts by itself when the host has chosen it.", "Elle commence toute seule quand l'hôte l'a choisie.", "Empieza sola cuando el anfitrión la elige."),
                                   Words("Waiting for the host", "En attente de l'hôte", "Esperando al anfitrión")));
            const std::string players = Words("Players", "Joueurs", "Jugadores"), names = Names();
            if (host) all.push_back(Link(players, Words("See who is here, or remove somebody.", "Voir qui est là, ou exclure quelqu'un.", "Mira quién está o expulsa a alguien."), names, [] { Open(OnlineListing::Players()); }));
            else all.push_back(Info(players, Words("Who is in the room.", "Qui est dans la salle.", "Quién está en la sala."), names));
            if (host && OnlineWatch::Possible()) {
                if (const std::string own = OnlineWatch::OwnCode(); OnlineWatch::Allowed() == Watching::OwnCode && !own.empty())
                    all.push_back(code(Words("Code to watch", "Code pour regarder", "Código para mirar"), Words("Copies it. Nobody can take a seat with this code.", "Le copie. Ce code ne permet pas de jouer.", "Lo copia. Con este código nadie puede jugar."), own));
                if (!OnlineWatch::Watchers().empty())
                    all.push_back(Link(Words("Watching", "Regardent", "Miran"), Words("See who watches, or send somebody away.", "Voir qui regarde, ou renvoyer quelqu'un.", "Mira quién está mirando o expulsa a alguien."), OnlineWatch::NameList(), [] { Open(WatchersScreen()); }));
            } else if (const std::string list = OnlineWatch::NameList(); !host && !list.empty()) {
                all.push_back(Info(Words("Watching", "Regardent", "Miran"), Words("They see the match, without a seat.", "Ils voient la partie, sans jouer.", "Ven la partida, sin jugar."), list));
            }
            if (host)
                all.push_back(Link(Words("Settings", "Réglages", "Ajustes"), OnlineListing::Status(), Words("Change", "Modifier", "Cambiar"), [] { Open(OnlineListing::Form()); }));
            else if (!watching)
                all.push_back(Info(Words("Time for a turn", "Temps par tour", "Tiempo por turno"), Words("When a player's time runs out, the computer finishes that turn.", "Le temps écoulé, l'ordinateur finit le tour du joueur.",
                                                                                                     "Al acabarse el tiempo, el ordenador termina ese turno."), OnlineListing::TimeLimit()));
            if (!watching)
                all.push_back(Link(QuickChat::ScreenTitle(), Words("Ready-made phrases for the others in the room.", "Des phrases toutes faites pour les autres joueurs.", "Frases hechas para los demás de la sala."),
                                   Words("Say something", "Dire quelque chose", "Decir algo"), [] { Open(QuickChatInLobby()); }));
            if (host)
                all.push_back({Words("Choose the match", "Choisir la partie", "Elegir la partida"), Words("Starts for everybody in the room.", "Commence pour tous dans la salle.", "Empieza para todos en la sala."), [] {
                    if (OnlineRoom::PlayerCount() < 2 && OnlineWatch::Watchers().empty())
                        Say(Words("Nobody else is here yet. Give your friends the room's link or code.",
                                  "Il n'y a encore personne. Donnez le lien ou le code à vos amis.",
                                  "Aún no hay nadie más. Da el enlace o el código a tus amigos."));
                    else Leave(kPlayers, true);
                }});
            all.push_back({host ? Words("Close the room", "Fermer la salle", "Cerrar la sala") : Words("Leave the room", "Quitter la salle", "Salir de la sala"), "", AskToLeave});
            return all;
        },
        .parent = &Main(),
        .each = [] {
            if (OnlineRoom::Where() == OnlineRoom::State::None) ShowProblem(true);
            else if (OnlineRoom::IsHost()) OnlineListing::ShowRefusal();
            AskAboutWatchers();
            RefreshWhenChanged();
        },
        .back = AskToLeave,
        .icon = 3,
        .panel = true};
    return screen;
}

namespace {

char32_t CodeLetter(char32_t typed) {
    if (typed >= 'a' && typed <= 'z') typed -= 'a' - 'A';
    return typed < 0x80 && typed != 0 && std::string(netplay::kCodeAlphabet).find(static_cast<char>(typed)) != std::string::npos ? typed : 0;
}

bool g_toWatch = false;    // what the typed code is for

const Screen& TypeCode() {
    static Field code{
        .label = [] { return Words("Code: ", "Code : ", "Código: "); },
        .help = [] { return Words("Type the code that the host gave you, then press Enter.", "Tapez le code que l'hôte vous a donné, puis Entrée.",
                                  "Escribe el código que te dio el anfitrión y pulsa Intro."); },
        .most = netplay::kCodeLength,
        .take = CodeLetter,
        .done = [] {
            if (code.text.size() != netplay::kCodeLength) {
                Say(Words("A code has six letters and digits.", "Un code a six lettres et chiffres.", "Un código tiene seis letras y números."));
                return;
            }
            if (g_toWatch) OnlineRoom::Watch(code.text);
            else OnlineRoom::Join(code.text);
            OpenLobby(Main());
        }};
    static const Screen screen{.title = [] { return g_toWatch ? Words("Watch a match", "Regarder une partie", "Mirar una partida") : Words("Join a room", "Rejoindre une salle", "Unirse a una sala"); },
                               .buttons = [] { return std::vector<Button>{{g_toWatch ? Words("Watch", "Regarder", "Mirar") : Words("Join", "Rejoindre", "Entrar"), "", [] { code.done(); }}}; },
                               .parent = &Main(),
                               .icon = 3,
                               .field = &code,
                               .panel = true};
    return screen;
}
} // namespace

// Nothing here works without the online agreement, so whoever hasn't accepted it reads it first.
static void IfAccepted(void (*then)()) {
    if (FsPrivacy::Accepted()) return then();
    Open(FsPrivacy::Question([then](bool accepted) { accepted ? then() : BackTo(Main()); }));
}

const Screen& Settings() {
    static Field name{
        .most = 10,
        .take = NameLetter,
        .done = [] {
            if (name.text.find_first_not_of(' ') != std::string::npos) OnlineRoom::SetName(name.text);
            name.text = OnlineRoom::Name();
        }};
    static const Screen screen{
        .title = [] { return Words("Online settings", "Réglages en ligne", "Ajustes en línea"); },
        .buttons = [] {
            static std::string last;    // the name can also change in a window
            if (OnlineRoom::Name() != last) name.text = last = OnlineRoom::Name();
            return std::vector<Button>{
                Typed(Words("Your name", "Votre nom", "Tu nombre"),
                      Words("The others see this name in the match.", "Les autres voient ce nom dans la partie.", "Los demás ven este nombre en la partida."),
                      OnlineRoom::Name(), name),
                Link(Words("Online agreement", "Accord en ligne", "Acuerdo en línea"),
                     Words("What the server sees, and how to stop using it.", "Ce que le serveur voit, et comment arrêter.",
                           "Lo que ve el servidor, y cómo dejar de usarlo."),
                     FsPrivacy::Accepted() ? Words("Accepted", "Accepté", "Aceptado") : Words("Not accepted", "Non accepté", "Sin aceptar"),
                     [] { Open(FsPrivacy::Question([](bool) { BackTo(Settings()); }, false)); }),
                Link(Words("Server", "Serveur", "Servidor"), FsServerScreen::Help(), FsServerScreen::Name(), [] { Open(FsServerScreen::Choice()); })};
        },
        .parent = &Main(),
        .icon = 10,
        .panel = true};
    return screen;
}

const Screen& Main() {
    static const Screen screen{
        .title = [] { return Words("Play Online", "Jouer en ligne", "Jugar en línea"); },
        .buttons = [] {
            std::vector<Button> all;
            if (OnlineRoom::Where() == OnlineRoom::State::Open)
                all.push_back({Words("Back to the room", "Retour à la salle", "Volver a la sala"), "", [] { Open(Lobby()); }});
            else {
                all.push_back({Words("Find a room", "Trouver une salle", "Buscar una sala"),
                               Words("See which public rooms are open, and join one.", "Voir les salles publiques ouvertes et en rejoindre une.",
                                     "Mira qué salas públicas hay abiertas y entra en una."),
                               [] { IfAccepted([] { Open(FsRoomBrowser::Screen()); }); }});
                all.push_back({Words("Make a room", "Créer une salle", "Crear una sala"),
                               Words("For friends who type your code, or for everybody.", "Pour des amis qui tapent votre code, ou pour tous.",
                                     "Para amigos que escriban tu código, o para todos."),
                               [] { IfAccepted([] { OnlineListing::StartForm(); Open(OnlineListing::Form()); }); }});
                all.push_back({Words("Join with a code", "Rejoindre avec un code", "Entrar con un código"),
                               Words("Type the code that a friend gave you.", "Tapez le code qu'un ami vous a donné.",
                                     "Escribe el código que te dio un amigo."),
                               [] { IfAccepted([] { g_toWatch = false; Open(TypeCode()); }); }});
                all.push_back({Words("Watch a match", "Regarder une partie", "Mirar una partida"),
                               Words("See a match of others, from the start or partway.", "Voyez la partie des autres, depuis le début ou en cours.",
                                     "Mira la partida de otros, desde el principio o ya empezada."),
                               [] { IfAccepted([] { g_toWatch = true; Open(TypeCode()); }); }});
                all.push_back({Words("Online settings", "Réglages en ligne", "Ajustes en línea"),
                               Words("Your name, the online agreement and the server.", "Votre nom, l'accord en ligne et le serveur.",
                                     "Tu nombre, el acuerdo en línea y el servidor."),
                               [] { Open(Settings()); }});
            }
            return all;
        },
        .each = [] { ShowProblem(false); }};
    return screen;
}

} // namespace OnlineMenu
