#include "fs_server_screen.h"

#include <functional>
#include <string>
#include <vector>

#include "fs_home_server.h"
#include "fs_online.h"
#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_party.h"
#include "netplay/client.h"

namespace FsServerScreen {
using namespace FsGameMenu;
using FsOnline::Place;
namespace {

std::string OwnAddress() { return netplay::shortAddress(FsHomeServer::Address()); }

// A change ends what goes through the old server, so ask first when that is something.
void Change(Place place, const std::string& address, const std::string& then) {
    const auto change = [=] {
        FsParty::CloseRoom();
        FsOnline::Choose(place, address);
        Say(then, [] { BackTo(OnlineMenu::Main()); });
    };
    if (OnlineRoom::Where() != OnlineRoom::State::None)
        return Say(Words("Leave the room first.", "Quittez d'abord la salle.", "Sal primero de la sala."));
    if (FsParty::Look().code.empty()) return change();
    Ask(Words("Phones are connected through the server.\nDisconnect them?", "Des téléphones utilisent le serveur.\nLes déconnecter ?", "Hay móviles que usan el servidor.\n¿Desconectarlos?"),
        [change](bool yes) { if (yes) change(); });
}

const Screen& TypeAddress() {
    static Field address{
        .label = [] { return Words("Address: ", "Adresse : ", "Dirección: "); },
        .help = [] { return Words("Such as 192.168.1.20 or play.example.com. Then press Enter.", "Par exemple 192.168.1.20 ou play.example.com. Puis Entrée.",
                                  "Por ejemplo, 192.168.1.20 o play.example.com. Luego pulsa Intro."); },
        .most = 60,
        .take = [](char32_t c) { return c > 0x20 && c < 0x7F && std::string("<>{}%\\").find(static_cast<char>(c)) == std::string::npos ? c : 0; },
        .done = [] {
            const std::string server = netplay::serverAddress(address.text);
            if (server.empty()) return Say(Words("That isn't a server's address.", "Ce n'est pas l'adresse d'un serveur.", "No es la dirección de un servidor."));
            Change(Place::Other, server,
                   netplay::isEncrypted(server)
                       ? Words("The game uses this server now. Everyone\nin your room has to choose it too.",
                               "Le jeu utilise maintenant ce serveur.\nTous les joueurs de la salle doivent\nle choisir aussi.",
                               "El juego usa ahora este servidor. Todos\nlos de tu sala tienen que elegirlo\ntambién.")
                       : Words("The game uses this server now. Everyone\nin your room has to choose it too. The\nconnection isn't encrypted, which is fine\nat home. On the internet, others on the\nway could read along.",
                               "Le jeu utilise maintenant ce serveur.\nTous les joueurs doivent le choisir. La\nconnexion n'est pas chiffrée : c'est bien\nchez soi, mais sur Internet d'autres\npourraient lire.",
                               "El juego usa ahora este servidor. Todos\ntienen que elegirlo. La conexión no está\ncifrada: en casa está bien, pero en\ninternet otros podrían leerla."));
        }};
    if (address.text.empty() && FsOnline::Where() == Place::Other) address.text = netplay::shortAddress(FsOnline::Server());
    static const Screen screen{.title = [] { return Words("Another server", "Un autre serveur", "Otro servidor"); },
                               .buttons = [] { return std::vector<Button>{{Words("Use it", "L'utiliser", "Usarlo"), "", [] { address.done(); }}}; },
                               .parent = &Choice(),
                               .icon = 3,
                               .field = &address,
                               .panel = true};
    return screen;
}

} // namespace

std::string Name() {
    switch (FsOnline::Where()) {
    case Place::Here: return Words("this computer", "cet ordinateur", "este ordenador");
    case Place::Other: return netplay::shortAddress(FsOnline::Server());
    default: return "Suit Yourself";
    }
}

static std::string Label() { return Words("Server: ", "Serveur : ", "Servidor: ") + Name(); }
std::string Help() {
    if (FsOnline::Where() == Place::Here)
        return Words("The others type this as their server: ", "Les autres tapent ceci comme serveur : ", "Los demás escriben esto como servidor: ") + OwnAddress();
    return Words("Play at home without the internet, or use another server.", "Jouer chez soi sans Internet, ou utiliser un autre serveur.",
                 "Juega en casa sin internet o usa otro servidor.");
}

const Screen& Choice() {
    static const Screen screen{
        .title = Label,
        .buttons = [] {
            return std::vector<Button>{
                {Words("Suit Yourself's server", "Serveur de Suit Yourself", "Servidor de Suit Yourself"),
                 Words("To play with anyone over the internet.", "Pour jouer avec tous par Internet.", "Para jugar con cualquiera por internet."),
                 [] { Change(Place::Ours, "", Words("The game uses Suit Yourself's server now.", "Le jeu utilise maintenant le serveur\nde Suit Yourself.", "El juego usa ahora el servidor de\nSuit Yourself.")); }},
                {Words("This computer", "Cet ordinateur", "Este ordenador"),
                 Words("For players on the same home network. No internet needed.", "Pour des joueurs du même réseau, sans Internet.", "Para jugadores de la misma red, sin internet."),
                 [] {
                     Change(Place::Here, "",
                            Words("Make a room now. The others choose\n\"Another server\" and type:\n", "Créez une salle. Les autres choisissent\n\"Un autre serveur\" et tapent :\n",
                                  "Crea una sala. Los demás eligen\n\"Otro servidor\" y escriben:\n") + OwnAddress() +
                                Words("\nIf your computer asks whether the game may\nuse the network, allow it.", "\nSi l'ordinateur demande d'autoriser le jeu\nsur le réseau, acceptez.",
                                      "\nSi el ordenador pregunta si el juego puede\nusar la red, permítelo."));
                 }},
                {Words("Another server", "Un autre serveur", "Otro servidor"),
                 Words("A friend's computer, or a server that somebody else runs.", "L'ordinateur d'un ami, ou un serveur géré par quelqu'un d'autre.", "El ordenador de un amigo o un servidor de otra persona."),
                 [] { Open(TypeAddress()); }}};
        },
        .parent = &OnlineMenu::Settings()};
    return screen;
}

} // namespace FsServerScreen
