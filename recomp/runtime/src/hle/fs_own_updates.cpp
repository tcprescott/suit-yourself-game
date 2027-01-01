// Offers to open the page with a newer version, when something needs one. fs_update.h does the looking, and Help and about
// (fs_own_about.cpp) has the rest.
#include "fs_own_screens.h"

#include <string>
#include <utility>

#include "fs_input.h"
#include "fs_update.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace {

void OpenPage(const std::function<void()>& then) {
    if (FsUpdate::OpenPage()) {
        Say(Words("The page is open in your browser. Close the game before you open the new installer. Your saves and settings stay.",
                  "La page est ouverte dans votre navigateur. Fermez le jeu avant d'ouvrir le nouvel installateur. Vos sauvegardes et réglages restent.",
                  "La página está abierta en tu navegador. Cierra el juego antes de abrir el nuevo instalador. Tus partidas y ajustes se conservan."), then);
        return;
    }
    FsInput::CopyText(FsUpdate::Page());
    Say(Words("No browser could be opened. The page's address is copied, so you can paste it in one.",
              "Aucun navigateur n'a pu s'ouvrir. L'adresse de la page est copiée : collez-la dans un navigateur.",
              "No se pudo abrir ningún navegador. La dirección está copiada para que la pegues en uno."), then);
}
} // namespace

void OfferUpdate(const std::string& text, std::function<void()> then) {
    Ask(text + "\n" + Words("Open the download page in your browser?", "Ouvrir la page de téléchargement dans votre navigateur ?",
                            "¿Abrir la página de descarga en tu navegador?"),
        [then = std::move(then)](bool yes) {
            if (yes) OpenPage(then);
            else if (then) then();
        });
}
} // namespace FsOwnScreens
