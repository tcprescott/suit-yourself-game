// Boards, texture packs, mods and replays on screens in the game's own style. The menu bar has windows for the same
// things; both use what is in fs_downloads.h, fs_mods.h and fs_replay.h, so they always show the same.
#include "fs_own_screens.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "board_editor.h"
#include "fs_board_browser.h"
#include "fs_builtin_mods.h"
#include "fs_downloads.h"
#include "fs_match_entry.h"
#include "fs_match_log.h"
#include "fs_menu.h"
#include "fs_mods.h"
#include "fs_replay.h"
#include "mod_editor.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace {
using community::Status;

// Texts of others for the game's text boxes: no tags, and not too long.
std::string Plain(std::string text, size_t most = 300) {
    std::ranges::replace(text, '<', '(');
    std::ranges::replace(text, '>', ')');
    if (text.size() <= most) return text;
    while (most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0u) == 0x80u) --most;
    return text.substr(0, most) + "...";
}
std::string Line(std::string text) {
    std::ranges::replace(text, '\n', ' ');
    return Plain(std::move(text), 90);
}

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

// Shows the buttons again when what `state` says has changed.
void Follow(std::string state) {
    static std::string before;
    if (state == before) return;
    before = std::move(state);
    Refresh();
}

// ---- texture packs ----

community::Pack g_packShown;

const Screen& Pack() {
    static const Screen screen{
        .title = [] { return Plain(g_packShown.name, 60); },
        .buttons = [] {
            auto& packs = FsDownloads::TexturePacks();
            const bool have = packs.installed().contains(g_packShown.id), used = FsDownloads::CurrentPack() == g_packShown.id;
            const Status status = packs.status(g_packShown.id);
            const std::string help = Line(status.message.empty() ? g_packShown.about : status.message);
            std::vector<Button> buttons;
            if (status.busy()) {
                buttons.push_back({Doing(status), Words("Press OK to stop it.", "OK pour arrêter.", "OK para detenerla."), [] { FsDownloads::TexturePacks().cancel(g_packShown.id); }});
            } else if (have) {
                buttons.push_back({used ? Words("In use", "Utilisé", "En uso") : Words("Use it", "Utiliser", "Usar"), help,
                                   [used] { FsDownloads::UsePack(used ? "" : g_packShown.id); }});
            } else if (g_packShown.mod != 0) {
                buttons.push_back({Words("Download", "Télécharger", "Descargar"), help, [] { FsDownloads::TexturePacks().download(g_packShown); }});
            } else {
                buttons.push_back({Words("Get it by hand", "L'obtenir à la main", "Conseguirlo a mano"),
                                   Words("Its files are on a site that programs may not read.", "Ses fichiers sont sur un site fermé aux programmes.",
                                         "Sus archivos están en un sitio cerrado a los programas."),
                                   [] { FsMenu::OpenWindow("Texture packs", FsDownloads::DrawTextures, FsDownloads::kTexturesSize); }});
            }
            buttons.push_back({Words("About this pack", "À propos du pack", "Sobre este paquete"), Line(Words("By ", "Par ", "De ") + g_packShown.author),
                               [] { Say(Plain(g_packShown.about + "\n" + Words("By ", "Par ", "De ") + g_packShown.author)); }});
            if (have && !status.busy()) {
                buttons.push_back({Words("Remove", "Supprimer", "Eliminar"), Words("Takes it off this computer.", "L'enlève de cet ordinateur.", "Lo quita de este ordenador."), [] {
                                       Ask(Words("Remove this texture pack?", "Supprimer ce pack de textures ?", "¿Eliminar este paquete de texturas?"), [](bool yes) {
                                           if (!yes) return;
                                           if (FsDownloads::CurrentPack() == g_packShown.id) FsDownloads::UsePack("");
                                           if (const std::string wrong = FsDownloads::TexturePacks().remove(g_packShown.id); !wrong.empty()) Say(Plain(wrong));
                                       });
                                   }});
            }
            return buttons;
        },
        .parent = &TexturePacks(),
        .each = [] {
            auto& packs = FsDownloads::TexturePacks();
            const Status status = packs.status(g_packShown.id);
            Follow(g_packShown.id + Doing(status) + status.message + FsDownloads::CurrentPack() + (packs.installed().contains(g_packShown.id) ? "+" : ""));
        },
        .icon = 10};
    return screen;
}

// ---- replays ----

void Watch(const std::string& path) {
    if (Replay::PlayNext(path, true)) FsMatchEntry::Request();
}
} // namespace

const Screen& Boards() {
    static const Screen screen{
        .title = [] { return Words("Boards", "Plateaux", "Tableros"); },
        .buttons = [] {
            return std::vector<Button>{
                {Words("Find boards", "Trouver des plateaux", "Buscar tableros"),
                 Words("Search the boards of the Custom Street community.", "Cherchez parmi les plateaux de la communauté Custom Street.", "Busca entre los tableros de la comunidad Custom Street."),
                 [] { FsBoardBrowser::Open(false); }},
                {Words("Downloaded boards", "Plateaux téléchargés", "Tableros descargados"),
                 Words("Play, update or remove them.", "Jouez-y, mettez-les à jour ou supprimez-les.", "Juégalos, actualízalos o elimínalos."), [] { FsBoardBrowser::Open(true); }},
                {Words("Boards in a window", "Plateaux en fenêtre", "Tableros en ventana"),
                 Words("The same list in a window beside the game.", "La même liste dans une fenêtre à côté du jeu.", "La misma lista en una ventana junto al juego."),
                 [] { FsDownloads::OpenBoards(); }},
                {Words("Board editor", "Éditeur de plateaux", "Editor de tableros"),
                 Words("Make your own boards, in a window beside the game.", "Créez vos plateaux, dans une fenêtre à côté du jeu.",
                       "Crea tus tableros, en una ventana junto al juego."), [] { BoardEditor::Open(); }},
            };
        },
        .parent = &OwnMenu()};
    return screen;
}

const Screen& TexturePacks() {
    static const Screen screen{
        .title = [] { return Words("Texture packs", "Packs de textures", "Paquetes de texturas"); },
        .buttons = [] {
            const std::string used = FsDownloads::CurrentPack(), mark = Words(" (in use)", " (utilisé)", " (en uso)");
            std::vector<Button> buttons{{Words("Original graphics", "Graphismes d'origine", "Gráficos originales") + (used.empty() ? mark : ""), "", [] { FsDownloads::UsePack(""); }}};
            for (const auto& pack : community::packs()) {
                buttons.push_back({Plain(pack.name, 60) + (used == pack.id ? mark : ""), Line(pack.about), [pack] {
                                       g_packShown = pack;
                                       Open(Pack());
                                   }});
            }
            return buttons;
        },
        .parent = &Picture(),
        .icon = 10};
    return screen;
}

const Screen& Mods() {
    static const Screen screen{
        .title = [] { return std::string("Mods"); },
        .buttons = [] {
            std::vector<Button> buttons;
            bool own = false;
            for (const auto& mod : FsMods::List()) {
                using State = FsMods::Listed::State;
                const std::string state = mod.chosenOff            ? Words("off", "non", "no")
                                          : mod.state == State::Off || (!mod.problem.empty() && mod.state != State::On) ? Words("doesn't work", "ne marche pas", "no funciona")
                                                                                                                       : Words("on", "oui", "sí");
                const std::string help = !mod.problem.empty() ? mod.problem
                                         : mod.restart ? Words("Start the game again for this to count.", "Redémarrez le jeu pour l'appliquer.", "Reinicia el juego para aplicarlo.")
                                         : mod.builtIn ? Words(mod.builtIn->about, mod.builtIn->aboutFrench, mod.builtIn->aboutSpanish)
                                                       : Words("Turns it on or off.", "L'active ou le désactive.", "Lo activa o desactiva.");
                own |= mod.builtIn == nullptr;
                const std::string name = mod.builtIn ? Words(mod.name.c_str(), mod.builtIn->french, mod.builtIn->spanish) : Plain(mod.name, 40);
                buttons.push_back({name + ": " + state, Line(help), {}, [name = mod.name, on = mod.chosenOff](int) { FsMods::Turn(name, on); }});
            }
            buttons.push_back({Words("Mod editor", "Éditeur de mods", "Editor de mods"),
                               !own ? Words("You have no mods of your own yet. Write one in a window beside the game.", "Aucun mod à vous pour l'instant. Écrivez-en un dans une fenêtre.",
                                                       "Aún no tienes mods propios. Escribe uno en una ventana.")
                                               : Words("Write your own mods, in a window beside the game.", "Écrivez vos mods, dans une fenêtre à côté du jeu.",
                                                       "Escribe tus mods, en una ventana junto al juego."),
                               [] { ModEditor::Open(); }});
            return buttons;
        },
        .parent = &OwnMenu()};
    return screen;
}

const Screen& Replays() {
    static const Screen screen{
        .title = [] { return Words("Replays", "Rediffusions", "Repeticiones"); },
        .buttons = [] {
            std::vector<Button> buttons;
            for (const auto& match : Replay::Matches()) {
                buttons.push_back({Plain(match.name, 60), Words("Watch this match again.", "Revoir cette partie.", "Ver esta partida otra vez."),
                                   [path = match.path] { Watch(path); }});
            }
            if (!MatchLog::IsOn())
                buttons.insert(buttons.begin(), {Words("Record matches: ", "Enregistrer les parties : ", "Grabar partidas: ") + Words("off", "non", "no"),
                                                 Words("Turn this on to watch your next matches again.", "Activez-le pour revoir vos prochaines parties.",
                                                       "Actívalo para volver a ver tus próximas partidas."), [] { MatchLog::SetOn(true); }});
            else if (buttons.empty())
                buttons.push_back({Words("Back", "Retour", "Atrás"), Words("Matches that you play from now on appear here.", "Vos prochaines parties apparaîtront ici.",
                                                                         "Aquí aparecerán tus próximas partidas."), [] { Back(); }});
            return buttons;
        },
        .parent = &OwnMenu()};
    return screen;
}
} // namespace FsOwnScreens
