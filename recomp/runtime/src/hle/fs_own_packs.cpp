// Graphics > Texture packs: what each pack is, and downloading, using and removing it. It is a list with details
// (fs_list_panel.h). The menu bar has a window for the same, and both use what is in fs_downloads.h.
#include "fs_own_screens.h"

#include <cstdio>
#include <string>
#include <vector>

#include "fs_downloads.h"
#include "fs_list_panel.h"
#include "fs_menu.h"

namespace FsOwnScreens {
using FsGameMenu::Words;
namespace PackList {    // named, because the runtime's files are compiled together
using community::Status;
using FsListPanel::Tone;

std::string Megabytes(uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, " %.1f MB", static_cast<double>(bytes) / 1e6);
    return bytes < 100000 ? "" : text;
}
// What a download is doing.
std::string Doing(const Status& status) {
    switch (status.step) {
    case Status::Step::Waiting: return Words("Waiting for the others", "En attente des autres", "Esperando a los demás");
    case Status::Step::Downloading: return Words("Downloading", "Téléchargement", "Descargando") + Megabytes(status.bytes);
    case Status::Step::Unpacking: return Words("Unpacking", "Décompression", "Descomprimiendo");
    default: return {};
    }
}

std::string g_problem, g_problemOf;    // why a pack couldn't be removed

FsListPanel::Entry Line(const community::Pack& pack, bool have, bool used) {
    auto& packs = FsDownloads::TexturePacks();
    const Status status = packs.status(pack.id);
    const std::string id = pack.id;
    FsListPanel::Entry entry{.key = id,
                             .name = pack.name,
                             .mark = status.busy() ? Words("Loading", "En cours", "En curso") : used ? Words("In use", "Utilisé", "En uso") : have ? Words("Ready", "Prêt", "Listo") : std::string(),
                             .under = Words("By ", "Par ", "De ") + pack.author};
    if (status.busy()) entry.texts.push_back({"", Doing(status), Tone::Good});
    else if (!status.message.empty()) entry.texts.push_back({"", status.message, status.step == Status::Step::Failed ? Tone::Bad : Tone::Good});
    if (g_problemOf == id) entry.texts.push_back({"", g_problem, Tone::Bad});
    entry.texts.push_back({"", pack.about});
    entry.texts.push_back({Words("License", "Licence", "Licencia"), pack.license, Tone::Soft});
    if (status.busy()) {
        entry.actions.push_back({Words("Stop", "Arrêter", "Detener"), [id] { FsDownloads::TexturePacks().cancel(id); }});
    } else if (have) {
        entry.actions.push_back({used ? Words("Stop using it", "Ne plus l'utiliser", "Dejar de usarlo") : Words("Use it", "Utiliser", "Usar"), [id, used] { FsDownloads::UsePack(used ? "" : id); }});
    } else if (pack.mod != 0) {
        entry.actions.push_back({Words("Download", "Télécharger", "Descargar"), [pack] { FsDownloads::TexturePacks().download(pack); }});
    } else {
        entry.texts.push_back({"", Words("Its files are on a site that programs may not read.", "Ses fichiers sont sur un site fermé aux programmes.", "Sus archivos están en un sitio cerrado a los programas."), Tone::Soft});
        entry.actions.push_back({Words("Get it by hand", "L'obtenir à la main", "Conseguirlo a mano"), [] { FsMenu::OpenWindow("Texture packs", FsDownloads::DrawTextures, FsDownloads::kTexturesSize); }});
    }
    if (have && !status.busy())
        entry.actions.push_back({Words("Remove", "Supprimer", "Eliminar"), [id] {
                                     if (FsDownloads::CurrentPack() == id) FsDownloads::UsePack("");
                                     g_problem = FsDownloads::TexturePacks().remove(id);
                                     g_problemOf = g_problem.empty() ? "" : id;
                                 }, Words("Really remove it?", "Vraiment supprimer ?", "¿Eliminarlo?")});
    return entry;
}

std::vector<FsListPanel::Entry> Lines() {
    const std::string current = FsDownloads::CurrentPack();
    std::vector<FsListPanel::Entry> lines{{.key = "original",
                                           .name = Words("Original graphics", "Graphismes d'origine", "Gráficos originales"),
                                           .mark = current.empty() ? Words("In use", "Utilisé", "En uso") : std::string(),
                                           .texts = {{"", Words("The game's own pictures, as they are on your disc.", "Les images du jeu, telles que sur votre disque.", "Las imágenes del juego, tal como están en tu disco.")}}}};
    if (!current.empty()) lines[0].actions.push_back({Words("Use them", "Les utiliser", "Usarlos"), [] { FsDownloads::UsePack(""); }});
    const auto installed = FsDownloads::TexturePacks().installed();
    for (const auto& pack : community::packs()) lines.push_back(Line(pack, installed.contains(pack.id), current == pack.id));
    return lines;
}
} // namespace PackList

const FsGameMenu::Screen& TexturePacks() {
    static const FsListPanel::List list{
        .entries = [](int) { return PackList::Lines(); },
        .help = [] { return Words("New pictures for the game, made by players.", "De nouvelles images pour le jeu, faites par des joueurs.", "Imágenes nuevas para el juego, hechas por jugadores."); }};
    static const FsGameMenu::Screen screen =
        FsListPanel::MakeScreen(list, {.title = [] { return Words("Texture packs", "Packs de textures", "Paquetes de texturas"); }, .parent = &Picture(), .icon = 10});
    return screen;
}
} // namespace FsOwnScreens
