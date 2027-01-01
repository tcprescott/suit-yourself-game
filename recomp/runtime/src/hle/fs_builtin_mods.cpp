#include "fs_builtin_mods.h"

#include "scripting/builtin.h"

namespace FsMods {
const std::vector<BuiltInMod>& BuiltInMods() {
    struct Words {
        const char* id;     // the script's file
        const char *name, *french, *spanish, *about, *aboutFrench, *aboutSpanish;
        ModGroup group;
        InWords original, changed;
    };
    static constexpr Words kWords[] = {
        {"memory_block_same_size", "Memory Block, same size", "Blocs en bloc, même taille", "Triles, mismo tamaño",
         "One Bowser, and the size of a block gives nothing away.", "Un seul Bowser, et la taille d'un bloc ne révèle rien.",
         "Un solo Bowser, y el tamaño de un bloque no revela nada.",
         ModGroup::Rules,
         {"Up to three Bowsers, and the size of a block is a hint.", "Jusqu'à trois Bowser, et la taille d'un bloc est un indice.", "Hasta tres Bowsers, y el tamaño de un bloque es una pista."},
         {"One Bowser, and all six blocks are small.", "Un seul Bowser, et les six blocs sont petits.", "Un solo Bowser, y los seis bloques son pequeños."}},
        {"tax_office", "Tax office takes 5%", "Hôtel des impôts à 5 %", "Tesorería al 5 %",
         "Visitors pay 5% of their net worth, not 10%.", "Les visiteurs paient 5 % de leurs biens, pas 10 %.", "Los visitantes pagan el 5 % de sus bienes, no el 10 %.",
         ModGroup::Rules,
         {"Visitors pay 10% of their net worth.", "Les visiteurs paient 10 % de leurs biens.", "Los visitantes pagan el 10 % de sus bienes."},
         {"They pay 5%. The owner still gets 5% back.", "Ils paient 5 %. Le propriétaire reçoit toujours 5 %.", "Pagan el 5 %. El propietario sigue recibiendo el 5 %."}},
        {"homes", "Homes cost 60 per level", "Maisons à 60 par niveau", "Casas a 60 por nivel",
         "Visitors pay 60 for each of the owner's levels, not 30.", "Les visiteurs paient 60 par niveau du propriétaire, pas 30.",
         "Los visitantes pagan 60 por nivel del propietario, no 30.",
         ModGroup::Rules,
         {"Visitors pay 30 for each level of the owner.", "Les visiteurs paient 30 par niveau du propriétaire.", "Los visitantes pagan 30 por nivel del propietario."},
         {"They pay 60 for each level.", "Ils paient 60 par niveau.", "Pagan 60 por nivel."}},
        {"three_star_shops", "Cheaper three-star shops", "Boutiques 3* moins chères", "Locales de tres estrellas baratos",
         "They cost 500, not 1000, and their first price is 100, not 200.", "Elles coûtent 500, pas 1000. Leur premier prix est 100, pas 200.",
         "Cuestan 500, no 1000. Su primer precio es 100, no 200.",
         ModGroup::Rules,
         {"They cost 1000, and their first price is 200.", "Elles coûtent 1000. Leur premier prix est 200.", "Cuestan 1000. Su primer precio es 200."},
         {"They cost 500, and their first price is 100. Those that stand already stay as they are.", "Elles coûtent 500. Leur premier prix est 100. Celles déjà construites ne changent pas.", "Cuestan 500. Su primer precio es 100. Los ya construidos no cambian."}},
        {"stock_sales", "Computers notice all stock", "L'ordi voit toutes les actions", "La máquina ve todas las acciones",
         "They sell stock to hurt you even if you hold fewer than 99.", "Il vend pour vous nuire même si vous en avez moins de 99.",
         "Vende para perjudicarte aunque tengas menos de 99.",
         ModGroup::Computers,
         {"Computer players only sell stock to hurt a rival who holds 99 or more in the district.", "L'ordinateur ne vend pour nuire à un rival que s'il a au moins 99 actions du quartier.", "La máquina solo vende para perjudicar a un rival con 99 acciones o más en el barrio."},
         {"They do so however much the rival holds.", "Il le fait quel que soit le nombre d'actions du rival.", "Lo hace tenga las que tenga el rival."}},
        {"dice_throw", "Gentler dice throw", "Lancer de dé plus doux", "Tiro de dado más suave",
         "The die flies straight and turns slowly. The rolls are the same.", "Le dé vole droit et tourne lentement. Les résultats restent les mêmes.",
         "El dado vuela recto y gira despacio. Las tiradas son las mismas.",
         ModGroup::Looks,
         {"The die is thrown to a side and spins fast.", "Le dé part de côté et tourne vite.", "El dado sale hacia un lado y gira rápido."},
         {"It flies straight and turns slowly. The rolls are the same.", "Il vole droit et tourne lentement. Les résultats restent les mêmes.", "Vuela recto y gira despacio. Las tiradas son las mismas."}},
        {"world_tour_colors", "World Tour colors", "Couleurs World Tour", "Colores de World Tour",
         "Custom Street World Tour's colors for players and characters.", "Les couleurs de Custom Street World Tour pour les joueurs.",
         "Los colores de Custom Street World Tour para los jugadores.",
         ModGroup::Looks,
         {"The game's 16 player colors.", "Les 16 couleurs de joueurs du jeu.", "Los 16 colores de jugador del juego."},
         {"Six of the colors look different, and characters get other ones, as in Custom Street World Tour.", "Six couleurs changent, et les personnages en ont d'autres, comme dans Custom Street World Tour.", "Seis colores cambian y los personajes tienen otros, como en Custom Street World Tour."}},
        {"chaos_vote", "Chaos vote", "Vote du chaos", "Voto del caos",
         "Phones join a random team, and the team votes on every move.", "Chaque téléphone rejoint une équipe au hasard, qui vote à chaque action.",
         "Cada móvil entra en un equipo al azar, que vota cada jugada.",
         ModGroup::Rules,
         {"Players choose their own moves.", "Les joueurs choisissent leurs actions.", "Cada jugador elige sus jugadas."},
         {"Phones join a random team, and the team votes on every move.", "Chaque téléphone rejoint une équipe au hasard, qui vote à chaque action.", "Cada móvil entra en un equipo al azar, que vota cada jugada."}},
    };
    static const std::vector<BuiltInMod> all = [] {
        std::vector<BuiltInMod> mods;
        for (const Words& words : kWords)
            for (const auto& script : scripting::builtIn())
                if (script.id == words.id)
                    mods.push_back({words.name, script.source, words.french, words.spanish, words.about, words.aboutFrench, words.aboutSpanish, words.group, words.original, words.changed});
        return mods;
    }();
    return all;
}
} // namespace FsMods
