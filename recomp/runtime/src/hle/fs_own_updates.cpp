// The screen in the game's menus that says whether a newer version is out. fs_update.h does the looking.
#include "fs_own_screens.h"

#include <string>
#include <utility>
#include <vector>

#include "fs_input.h"
#include "fs_privacy.h"
#include "fs_update.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace {

bool g_asked = false;    // the player pressed "Look now", and waits for the answer
const Screen* g_from = &OwnMenu();    // the one that led here

std::string IsOut(const std::string& version) {
    return Words("Version ", "La version ", "La versión ") + version + Words(" is out", " est sortie", " ya está disponible");
}
std::string YouHave() {
    return Words("You have version ", "Vous avez la version ", "Tienes la versión ") + FsUpdate::Current() + ".";
}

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

void Answer() {
    if (const std::string newer = FsUpdate::Newer(); !newer.empty()) OfferUpdate(IsOut(newer) + ". " + YouHave());
    else if (const std::string problem = FsUpdate::Problem(); !problem.empty()) Say(problem);
    else if (FsUpdate::IsTestBuild()) OfferUpdate("This is a test build. The newest version is " + FsUpdate::Newest() + ".");
    else Say(YouHave() + " " + Words("That is the newest one.", "C'est la plus récente.", "Es la más reciente."));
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

Button UpdatesButton(const Screen& from) {
    const auto open = [&from] {
        g_from = &from;
        Open(Updates());
    };
    if (const std::string newer = FsUpdate::Newer(); !newer.empty()) return {IsOut(newer), YouHave(), open};
    return {Words("Version ", "Version ", "Versión ") + FsUpdate::Current(),
            Words("Look for a newer one.", "Chercher une version plus récente.", "Buscar una más reciente."), open};
}

const Screen& Updates() {
    static const Screen screen{
        .title = [] { return Words("Updates", "Mises à jour", "Actualizaciones"); },
        .buttons = [] {
            std::vector<Button> all;
            if (const std::string newer = FsUpdate::Newer(); !newer.empty())
                all.push_back({Words("Get version ", "Obtenir la version ", "Obtener la versión ") + newer,
                               Words("Opens the download page in your browser.", "Ouvre la page de téléchargement dans votre navigateur.",
                                     "Abre la página de descarga en tu navegador."),
                               [] { OpenPage({}); }});
            all.push_back({FsUpdate::Looking() ? Words("Looking...", "Recherche...", "Buscando...")
                                               : Words("Look now", "Chercher maintenant", "Buscar ahora"),
                           YouHave(), [] {
                               g_asked = true;
                               FsUpdate::LookNow();
                           }});
            all.push_back({Words("Look once a day: ", "Chercher chaque jour : ", "Buscar cada día: ") +
                               (FsUpdate::IsOn() ? Words("on", "oui", "sí") : Words("off", "non", "no")),
                           FsUpdate::IsOn() && !FsPrivacy::Accepted()
                               ? Words("Starts once you accept the agreement in Play Online.", "Commence quand vous acceptez l'accord dans Jouer en ligne.",
                                       "Empieza cuando aceptes el acuerdo en Jugar en línea.")
                               : Words("Asks GitHub for the newest version. Sends nothing about you.",
                                 "Demande à GitHub la dernière version. N'envoie rien sur vous.",
                                 "Pregunta a GitHub por la última versión. No envía nada sobre ti."),
                           {}, [](int) { FsUpdate::SetOn(!FsUpdate::IsOn()); }});
            return all;
        },
        .each = [] {
            static bool looking = false;
            const bool before = std::exchange(looking, FsUpdate::Looking());
            if (before != looking) Refresh();
            if (g_asked && !looking) {
                g_asked = false;
                Answer();
            }
        },
        .back = [] {
            g_asked = false;
            BackTo(*g_from);
        },
        .icon = 10};
    return screen;
}
} // namespace FsOwnScreens
