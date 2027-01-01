// The player's own Miis on screens in the game's own style. What they do is in fs_miis.cpp and the Mii maker.
#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "fs_menu.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "fs_own_screens.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace {

FsMiis::Own g_mii;    // the one that is open

// A name is made by other people, and the game's texts have tags in "<" and ">".
std::string NameOf(FsMiis::Own mii) {
    std::ranges::replace(mii.name, '<', '(');
    std::ranges::replace(mii.name, '>', ')');
    return mii.name.empty() ? "-" : mii.name;
}

// The Mii maker and the file window change the list while a screen is open.
void FollowMiis() {
    static unsigned seen = 0;
    if (const unsigned now = FsMiis::LatestChanges().count; now != seen) {
        seen = now;
        Refresh();
    }
}

const Screen& MiiList();

const Screen& OneMii() {
    static const Screen screen{
        .title = [] { return NameOf(g_mii); },
        .buttons = [] {
            return std::vector<Button>{
                {Words("Change", "Modifier", "Cambiar"), Words("Opens the Mii maker.", "Ouvre le créateur de Mii.", "Abre el creador de Mii."), [] { FsMiis::Change(g_mii.slot); }},
                {Words("Remove", "Supprimer", "Eliminar"), Words("Takes it out of your Miis.", "L'enlève de vos Mii.", "Lo quita de tus Mii."), [] {
                     Ask(Words("Remove this Mii for good?", "Supprimer ce Mii pour toujours ?", "¿Eliminar este Mii para siempre?"), [](bool yes) {
                         if (!yes) return;
                         if (FsMiis::Remove(g_mii.slot)) BackTo(MiiList());
                         else Say(Words("The change could not be saved.", "Le changement n'a pas pu être enregistré.", "No se pudo guardar el cambio."));
                     });
                 }},
            };
        },
        .parent = &MiiList(),
        .each = [] {
            for (const auto& mii : FsMiis::List())    // the Mii maker can give it another name
                if (mii.slot == g_mii.slot && mii.name != g_mii.name) {
                    g_mii = mii;
                    BackTo(MiiList());
                }
        }};
    return screen;
}

const Screen& MiiList() {
    static const Screen screen{
        .title = [] { return Words("Your Miis", "Vos Mii", "Tus Mii"); },
        .buttons = [] {
            std::vector<Button> buttons;
            for (const auto& mii : FsMiis::List())
                buttons.push_back({NameOf(mii), Words("Change it or remove it.", "Le modifier ou le supprimer.", "Cambiarlo o eliminarlo."), [mii] {
                                       g_mii = mii;
                                       Open(OneMii());
                                   }});
            if (buttons.empty()) buttons.push_back({Words("Back", "Retour", "Atrás"), Words("You have no Miis yet.", "Vous n'avez pas encore de Mii.", "Aún no tienes ningún Mii."), [] { Back(); }});
            return buttons;
        },
        .parent = &Miis(),
        .each = FollowMiis};
    return screen;
}
} // namespace

const Screen& Miis() {
    static const Screen screen{
        .title = [] { return Words("Your Miis", "Vos Mii", "Tus Mii"); },
        .buttons = [] {
            if (!FsMiis::Usable())
                return std::vector<Button>{{Words("Repair", "Réparer", "Reparar"), Words("The file with your Miis can't be used.", "Le fichier de vos Mii est inutilisable.",
                                                                                         "El archivo de tus Mii no se puede usar."),
                                            [] { FsMenu::OpenWindow("Miis", FsMiis::DrawSettings); }}};
            std::vector<Button> buttons{
                {Words("Make a new Mii", "Créer un Mii", "Crear un Mii"), Words("Opens the Mii maker.", "Ouvre le créateur de Mii.", "Abre el creador de Mii."),
                 [] { FsMiiMaker::Open(std::nullopt); }},
                {Words("Your Miis", "Vos Mii", "Tus Mii") + " (" + std::to_string(FsMiis::List().size()) + ")",
                 Words("Change them or remove them.", "Les modifier ou les supprimer.", "Cambiarlos o eliminarlos."), [] { Open(MiiList()); }},
                {Words("Add from a file", "Ajouter depuis un fichier", "Añadir desde un archivo"),
                 Words("A Wii's Miis, or a single one. You can also drop the file on the game.", "Les Mii d'une Wii, ou un seul. Déposer le fichier marche aussi.",
                       "Los Mii de una Wii, o uno solo. También puedes soltarlo en el juego."), [] { FsMiis::AddFromFile(); }},
            };
            if (FsMiis::HasDolphin())
                buttons.push_back({Words("Add from Dolphin", "Ajouter depuis Dolphin", "Añadir desde Dolphin"),
                                   Words("Copies the Miis that you have in Dolphin.", "Copie les Mii que vous avez dans Dolphin.", "Copia los Mii que tienes en Dolphin."),
                                   [] { FsMiis::AddFromDolphin(); }});
            return buttons;
        },
        .parent = &OwnMenu(),
        .each = FollowMiis};
    return screen;
}
} // namespace FsOwnScreens
