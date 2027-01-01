// The player's own Miis, as a list with details (fs_list_panel.h). What they do is in fs_miis.cpp and the Mii maker.
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "fs_list_panel.h"
#include "fs_menu.h"
#include "fs_mii_maker.h"
#include "fs_miis.h"
#include "fs_own_screens.h"

namespace FsOwnScreens {
using FsGameMenu::Words;
namespace MiiList {    // named, because the runtime's files are compiled together

int g_notRemoved = -1;    // the place of one whose removal failed

// Looked up now and then, because it reads folders.
bool HasDolphin() {
    using Clock = std::chrono::steady_clock;
    static std::optional<Clock::time_point> looked;
    static bool has = false;
    if (const auto now = Clock::now(); !looked || now - *looked > std::chrono::seconds(5)) {
        looked = now;
        has = FsMiis::HasDolphin();
    }
    return has;
}

std::vector<FsListPanel::Entry> Lines() {
    if (!FsMiis::Usable())
        return {{.key = "repair",
                 .name = Words("Repair", "Réparer", "Reparar"),
                 .texts = {{"", Words("The file with your Miis can't be used.", "Le fichier de vos Mii est inutilisable.", "El archivo de tus Mii no se puede usar."), FsListPanel::Tone::Bad}},
                 .actions = {{Words("Repair", "Réparer", "Reparar"), [] { FsMenu::OpenWindow("Miis", FsMiis::DrawSettings); }}}}};
    std::vector<FsListPanel::Entry> lines;
    for (const auto& mii : FsMiis::List()) {
        FsListPanel::Entry line{.key = std::to_string(mii.slot), .name = mii.name.empty() ? "-" : mii.name};
        line.texts.push_back({"", Words("You can play as this Mii.", "Vous pouvez jouer avec ce Mii.", "Puedes jugar con este Mii.")});
        if (g_notRemoved == mii.slot)
            line.texts.push_back({"", Words("The change could not be saved.", "Le changement n'a pas pu être enregistré.", "No se pudo guardar el cambio."), FsListPanel::Tone::Bad});
        line.actions = {{Words("Change", "Modifier", "Cambiar"), [slot = mii.slot] { FsMiis::Change(slot); }},
                        {Words("Remove", "Supprimer", "Eliminar"), [slot = mii.slot] { g_notRemoved = FsMiis::Remove(slot) ? -1 : slot; },
                         Words("Really, for good?", "Pour toujours ?", "¿Para siempre?")}};
        lines.push_back(std::move(line));
    }
    if (HasDolphin())
        lines.push_back({.key = "dolphin",
                         .name = Words("Add from Dolphin", "Ajouter depuis Dolphin", "Añadir desde Dolphin"),
                         .mark = "+",
                         .texts = {{"", Words("Copies the Miis that you have in Dolphin.", "Copie les Mii que vous avez dans Dolphin.", "Copia los Mii que tienes en Dolphin.")}},
                         .actions = {{Words("Copy them", "Les copier", "Copiarlos"), FsMiis::AddFromDolphin}}});
    return lines;
}
} // namespace MiiList

const FsGameMenu::Screen& Miis() {
    static const FsListPanel::List list{
        .entries = [](int) { return MiiList::Lines(); },
        .below = [] {
            if (!FsMiis::Usable()) return std::vector<FsListPanel::Action>{};
            return std::vector<FsListPanel::Action>{{Words("Make a new Mii", "Créer un Mii", "Crear un Mii"), [] { FsMiiMaker::Open(std::nullopt); }},
                                                    {Words("Add from a file", "Depuis un fichier", "Desde un archivo"), FsMiis::AddFromFile}};
        },
        .help = [] { return Words("You can also drop a file with Miis on the game.", "Vous pouvez aussi déposer un fichier de Mii sur le jeu.", "También puedes soltar un archivo de Mii en el juego."); },
        .empty = [](int) { return Words("You have no Miis yet.", "Vous n'avez pas encore de Mii.", "Aún no tienes ningún Mii."); }};
    static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Your Miis", "Vos Mii", "Tus Mii"); }, .parent = &OwnMenu()});
    return screen;
}
} // namespace FsOwnScreens
