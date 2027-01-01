// Boards and mods on screens in the game's own style. The menu bar has windows for the same things; both use what is in
// fs_downloads.h and fs_mods.h, so they always show the same. Texture packs are in fs_own_packs.cpp, and replays in
// fs_own_replays.cpp.
#include "fs_own_screens.h"

#include <vector>

#include "board_editor.h"
#include "fs_board_browser.h"
#include "fs_downloads.h"
#include "fs_mods_menu.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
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

const Screen& Mods() { return FsModsMenu::Screen(); }
} // namespace FsOwnScreens
