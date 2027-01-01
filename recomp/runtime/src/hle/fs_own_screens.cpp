// What is on the screens of our own in the game's menus. To add an entry, add a button here; for a new screen, make
// another Screen and open it from a button. fs_game_menu.h has the parts. Six buttons fit; a longer list scrolls.
#include "fs_own_screens.h"

#include "fs_online_menu.h"
#include "fs_online_room.h"
#include "fs_tournament.h"
#include "fs_update.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
const Screen& OwnMenu() {
    static const Screen screen{
        .title = [] { return std::string("Suit Yourself"); },
        .buttons = [] {
            return std::vector<Button>{
                {Words("Tournament", "Tournoi", "Torneo"),
                 Words("Play a match with the same settings as everyone else.", "Jouez avec les mêmes réglages que tout le monde.",
                       "Juega con los mismos ajustes que los demás."),
                 [] { Open(FsTournament::List()); }},
                {Words("Boards", "Plateaux", "Tableros"),
                 Words("Get more boards, or make your own.", "Obtenez plus de plateaux ou créez les vôtres.", "Consigue más tableros o crea los tuyos."),
                 [] { Open(Boards()); }},
                {Words("Your Miis", "Vos Mii", "Tus Mii"),
                 Words("Bring in your own Miis or make new ones.", "Importez vos Mii ou créez-en de nouveaux.",
                       "Importa tus Mii o crea otros nuevos."),
                 [] { Open(Miis()); }},
                {Words("Mods", "Mods", "Mods"),
                 Words("Change the rules and more with small add-ons.", "Changez les règles et plus avec de petits ajouts.",
                       "Cambia las reglas y más con pequeños añadidos."),
                 [] { Open(Mods()); }},
                {Words("Replays", "Rediffusions", "Repeticiones"),
                 Words("Watch your matches again.", "Revoyez vos parties.", "Vuelve a ver tus partidas."),
                 [] { Open(Replays()); }},
                {FsUpdate::Newer().empty() ? Words("Help and about", "Aide et à propos", "Ayuda e información")
                                           : Words("Help and about (new version)", "Aide et à propos (mise à jour)", "Ayuda e información (versión nueva)"),
                 FsUpdate::Newer().empty() ? Words("Updates, reporting a problem, and the credits.", "Mises à jour, signaler un problème et crédits.",
                                                   "Actualizaciones, informar de un problema y créditos.")
                                           : OwnMenuHelp(),
                 [] { Open(About()); }},
            };
        }};
    return screen;
}

// Without a relay to play over, the original button stays.
const Screen* PlayOnline() { return OnlineRoom::Available() ? &OnlineMenu::Main() : nullptr; }

std::string OwnMenuHelp() {
    if (const std::string newer = FsUpdate::Newer(); !newer.empty())
        return Words("A new version of Suit Yourself is out: ", "Une nouvelle version de Suit Yourself est sortie : ",
                     "Hay una nueva versión de Suit Yourself: ") + newer;
    return Words("Everything that Suit Yourself adds to the game.", "Tout ce que Suit Yourself ajoute au jeu.",
                 "Todo lo que Suit Yourself añade al juego.");
}
} // namespace FsOwnScreens
