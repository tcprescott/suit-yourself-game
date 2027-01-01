#include "fs_builtin_mods.h"

#include "scripting/builtin.h"

namespace FsMods {
const std::vector<BuiltInMod>& BuiltInMods() {
    struct Words {
        const char* id;     // the script's file
        const char *name, *french, *spanish, *about, *aboutFrench, *aboutSpanish;
    };
    static constexpr Words kWords[] = {
        {"memory_block_same_size", "Memory Block, same size", "Blocs en bloc, même taille", "Triles, mismo tamaño",
         "One Bowser, and the size of a block gives nothing away.", "Un seul Bowser, et la taille d'un bloc ne révèle rien.",
         "Un solo Bowser, y el tamaño de un bloque no revela nada."},
        {"tax_office", "Tax office takes 5%", "Hôtel des impôts à 5 %", "Tesorería al 5 %",
         "Visitors pay 5% of their net worth, not 10%.", "Les visiteurs paient 5 % de leurs biens, pas 10 %.", "Los visitantes pagan el 5 % de sus bienes, no el 10 %."},
        {"homes", "Homes cost 60 per level", "Maisons à 60 par niveau", "Casas a 60 por nivel",
         "Visitors pay 60 for each of the owner's levels, not 30.", "Les visiteurs paient 60 par niveau du propriétaire, pas 30.",
         "Los visitantes pagan 60 por nivel del propietario, no 30."},
        {"three_star_shops", "Cheaper three-star shops", "Boutiques 3* moins chères", "Locales de tres estrellas baratos",
         "They cost 500, not 1000, and their first price is 100, not 200.", "Elles coûtent 500, pas 1000. Leur premier prix est 100, pas 200.",
         "Cuestan 500, no 1000. Su primer precio es 100, no 200."},
        {"stock_sales", "Computers notice all stock", "L'ordi voit toutes les actions", "La máquina ve todas las acciones",
         "They sell stock to hurt you even if you hold fewer than 99.", "Il vend pour vous nuire même si vous en avez moins de 99.",
         "Vende para perjudicarte aunque tengas menos de 99."},
        {"dice_throw", "Gentler dice throw", "Lancer de dé plus doux", "Tiro de dado más suave",
         "The die flies straight and turns slowly. The rolls are the same.", "Le dé vole droit et tourne lentement. Les résultats restent les mêmes.",
         "El dado vuela recto y gira despacio. Las tiradas son las mismas."},
        {"world_tour_colors", "World Tour colors", "Couleurs World Tour", "Colores de World Tour",
         "Custom Street World Tour's colors for players and characters.", "Les couleurs de Custom Street World Tour pour les joueurs.",
         "Los colores de Custom Street World Tour para los jugadores."},
    };
    static const std::vector<BuiltInMod> all = [] {
        std::vector<BuiltInMod> mods;
        for (const Words& words : kWords)
            for (const auto& script : scripting::builtIn())
                if (script.id == words.id)
                    mods.push_back({words.name, script.source, words.french, words.spanish, words.about, words.aboutFrench, words.aboutSpanish});
        return mods;
    }();
    return all;
}
} // namespace FsMods
