// The screen in the game's menus that says which version this is, who made what it is built from, and under which
// license. The README has the same credits: recomp/tests/credits.py checks that both name the same pages.
#include "fs_own_screens.h"

#include <SDL3/SDL_misc.h>

#include <string>
#include <utility>
#include <vector>

#include "fs_input.h"
#include "fs_list_panel.h"
#include "fs_privacy.h"
#include "fs_report.h"
#include "fs_update.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace AboutPanel {    // named, because the runtime's files are compiled together
using FsListPanel::Action;
using FsListPanel::Entry;
using FsListPanel::Text;
using FsListPanel::Tone;

std::string g_page;         // the one that was opened last
bool g_noBrowser = false;    // and it couldn't be

std::string NoBrowser() {
    return Words("No browser could be opened. The page's address is copied, so you can paste it in one.",
                 "Aucun navigateur n'a pu s'ouvrir. L'adresse de la page est copiée : collez-la dans un navigateur.",
                 "No se pudo abrir ningún navegador. La dirección está copiada para que la pegues en uno.");
}
Text Opened(const std::string& page) {    // what came of it, or nothing
    if (page != g_page) return {};
    if (g_noBrowser) return {"", NoBrowser(), Tone::Bad};
    return {"", Words("Its page is open in your browser.", "Sa page est ouverte dans votre navigateur.", "Su página está abierta en tu navegador."), Tone::Good};
}

struct Name { const char *en, *fr, *es; };
std::string In(const Name& name) { return Words(name.en, name.fr, name.es); }

// A line of the credits. Not every project says which license it has; then nothing is claimed.
struct Credit {
    const char* name;
    Name what;
    const char* license;    // as the project's own license file says
    const char* page;
    Name mark{"", "", ""};    // what it is for, in a word
    const char* by = "";
};
std::vector<Entry> Lines(const std::vector<Credit>& credits) {
    std::vector<Entry> lines;
    for (const Credit& credit : credits) {
        const std::string page = credit.page;
        lines.push_back({.key = page,
                         .name = credit.name,
                         .mark = In(credit.mark),
                         .under = *credit.by != 0 ? Words("By ", "Par ", "De ") + credit.by : std::string(),
                         .texts = {{"", In(credit.what)}, {Words("License", "Licence", "Licencia"), credit.license, Tone::Soft}, Opened(page)},
                         .actions = {{Words("Open its page", "Ouvrir sa page", "Abrir su página"), [page] {
                                          g_page = page;
                                          g_noBrowser = !SDL_OpenURL(page.c_str());
                                          if (g_noBrowser) FsInput::CopyText(page);
                                      }}}});
    }
    return lines;
}

std::vector<Entry> Community() {
    static const std::vector<Credit> all{
        {"Custom Street World Tour",
         {"Showed how much more a board can do. Many of its mods are part of Suit Yourself. Thank you to everyone who made World Tour, its mods and its boards!",
          "A montré tout ce qu'un plateau peut faire. Beaucoup de ses mods sont dans Suit Yourself. Merci à tous ceux qui ont fait World Tour, ses mods et ses plateaux !",
          "Mostró todo lo que puede hacer un tablero. Muchos de sus mods están en Suit Yourself. ¡Gracias a quienes hicieron World Tour, sus mods y sus tableros!"},
         "", "https://github.com/FortuneStreetModding/CustomStreetWorldTour"},
        {"Custom Street Map Manager",
         {"Puts World Tour's mods into the original game. Our rules and number tables for custom boards come from it.",
          "Met les mods de World Tour dans le jeu original. Nos règles et nos tables pour les plateaux personnalisés en viennent.",
          "Pone los mods de World Tour en el juego original. Nuestras reglas y tablas para tableros personalizados vienen de él."},
         "GNU GPL 3.0", "https://github.com/FortuneStreetModding/csmm-qt"},
        {"Fortune Avenue",
         {"The community's board editor, which ours learned from: automatic paths, the list of shops and the usual shop prices.",
          "L'éditeur de plateaux de la communauté, dont le nôtre s'inspire : chemins automatiques, liste des boutiques et prix habituels.",
          "El editor de tableros de la comunidad, del que aprendió el nuestro: caminos automáticos, lista de tiendas y precios habituales."},
         "GNU GPL 3.0", "https://github.com/FortuneStreetModding/fortune-avenue-qt"},
        {"FortuneStreetFixes",
         {"Documented the limits of large boards.", "A documenté les limites des grands plateaux.", "Documentó los límites de los tableros grandes."},
         "", "https://github.com/BoIitos/FortuneStreetFixes"},
    };
    return Lines(all);
}

std::vector<Entry> Downloads() {
    static const Name kBoards{"Boards", "Plateaux", "Tableros"}, kMusic{"Music", "Musique", "Música"}, kTextures{"Textures", "Textures", "Texturas"};
    static const std::vector<Credit> all{
        {"Fortune Street Modding",
         {"The boards you can download. Each belongs to the authors named there.", "Les plateaux à télécharger. Chacun appartient aux auteurs qui y sont nommés.",
          "Los tableros que puedes descargar. Cada uno es de los autores que se nombran allí."},
         "", "https://fortunestreetmodding.github.io", kBoards},
        {"nikkums.io", {"Music and backgrounds of those boards.", "Musique et décors de ces plateaux.", "Música y fondos de esos tableros."}, "", "https://nikkums.io/cswt/", kMusic},
        {"Faithful UHD Fortune Street",
         {"A texture pack. The game gets it from its own page when you ask for it.", "Un pack de textures. Le jeu le prend sur sa page quand vous le demandez.",
          "Un paquete de texturas. El juego lo obtiene de su página cuando lo pides."},
         "CC BY-NC-ND 4.0", "https://gamebanana.com/mods/691121", kTextures, "ItsPancho8"},
        {"Fortune Street HQ Texture Pack",
         {"A texture pack. The game gets it from its own page when you ask for it.", "Un pack de textures. Le jeu le prend sur sa page quand vous le demandez.",
          "Un paquete de texturas. El juego lo obtiene de su página cuando lo pides."},
         "", "https://drive.google.com/drive/folders/1MLcVs5P1bBjDxC5Q83Z0Y4tpixnzWMjP", kTextures, "Fixed Fun, Custom Street"},
    };
    return Lines(all);
}

std::vector<Entry> Projects() {
    static const Name kGame{"The game", "Le jeu", "El juego"}, kGraphics{"Graphics", "Graphismes", "Gráficos"}, kFont{"Font", "Police", "Letra"}, kMods{"Mods", "Mods", "Mods"},
        kBoards{"Boards", "Plateaux", "Tableros"}, kTools{"Tools", "Outils", "Herramientas"}, kOnline{"Online", "En ligne", "En línea"}, kDownloads{"Downloads", "Téléch.", "Descargas"},
        kSetUp{"Set-up", "Installation", "Instalación"}, kFontIs{"A font in our windows and menus.", "Une police de nos fenêtres et menus.", "Un tipo de letra de nuestras ventanas y menús."};
    static const std::vector<Credit> all{
        {"WiiCompiled",
         {"Translates and runs the game. Nothing here would work without it.", "Traduit et fait tourner le jeu. Rien ne marcherait sans lui.",
          "Traduce y ejecuta el juego. Nada de esto funcionaría sin él."},
         "GNU GPL 3.0", "https://github.com/patchzyy/Wiicompiled", kGame},
        {"Aurora", {"Draws the game's graphics on your graphics card.", "Affiche les graphismes du jeu avec votre carte graphique.", "Dibuja los gráficos del juego con tu tarjeta gráfica."}, "MIT",
         "https://github.com/encounter/aurora", kGraphics},
        {"Dawn", {"Talks to the graphics card, for Aurora.", "Parle à la carte graphique, pour Aurora.", "Habla con la tarjeta gráfica, para Aurora."}, "BSD 3-Clause",
         "https://dawn.googlesource.com/dawn", kGraphics},
        {"Dolphin",
         {"Its replacement fonts are in here, and our tests compare the game with the original running in it.",
          "Ses polices de remplacement sont ici, et nos tests comparent le jeu à l'original qu'il fait tourner.",
          "Sus tipos de letra de reemplazo están aquí, y nuestras pruebas comparan el juego con el original que ejecuta."},
         "GNU GPL 2.0+; Apache 2.0", "https://github.com/dolphin-emu/dolphin", kFont},
        {"Luau", {"Runs the mods.", "Fait tourner les mods.", "Ejecuta los mods."}, "MIT", "https://luau.org", kMods},
        {"Dear ImGui", {"Draws the tool windows and panels like this one.", "Dessine les fenêtres des outils et les panneaux comme celui-ci.", "Dibuja las ventanas de herramientas y paneles como este."},
         "MIT", "https://github.com/ocornut/imgui", kTools},
        {"ImGuiColorTextEdit", {"The mod editor's text box.", "La zone de texte de l'éditeur de mods.", "El cuadro de texto del editor de mods."}, "MIT",
         "https://github.com/goossens/ImGuiColorTextEdit", kMods},
        {"yaml-cpp", {"Reads board settings.", "Lit les réglages des plateaux.", "Lee los ajustes de los tableros."}, "MIT", "https://github.com/jbeder/yaml-cpp", kBoards},
        {"NanoSVG", {"Draws the icons of the board map.", "Dessine les icônes de la carte du plateau.", "Dibuja los iconos del mapa del tablero."}, "zlib",
         "https://github.com/memononen/nanosvg", kBoards},
        {"miniz", {"Unpacks downloads.", "Décompresse les téléchargements.", "Descomprime las descargas."}, "MIT", "https://github.com/richgel999/miniz", kDownloads},
        {"Mbed TLS", {"Secures connections.", "Sécurise les connexions.", "Protege las conexiones."}, "Apache 2.0 / GNU GPL 2.0+", "https://github.com/Mbed-TLS/mbedtls", kOnline},
        {"Inter", kFontIs, "SIL OFL 1.1", "https://github.com/rsms/inter", kFont},
        {"JetBrains Mono", kFontIs, "SIL OFL 1.1", "https://github.com/JetBrains/JetBrainsMono", kFont},
        {"Nunito Sans", kFontIs, "SIL OFL 1.1", "https://github.com/Fonthausen/NunitoSans", kFont},
        {"nod", {"Reads the disc file during set-up.", "Lit le fichier du disque à l'installation.", "Lee el archivo del disco en la instalación."}, "MIT / Apache 2.0",
         "https://github.com/encounter/nod", kSetUp},
        {"llvm-mingw", {"The compiler of the set-up.", "Le compilateur de l'installation.", "El compilador de la instalación."}, "ISC; Apache 2.0 (LLVM)",
         "https://github.com/mstorsjo/llvm-mingw", kSetUp},
        {"python-build-standalone", {"Runs the set-up.", "Fait tourner l'installation.", "Ejecuta la instalación."}, "MPL 2.0", "https://github.com/astral-sh/python-build-standalone", kSetUp},
        {"AppImage runtime", {"Starts the Linux version.", "Démarre la version Linux.", "Inicia la versión de Linux."}, "MIT", "https://github.com/AppImage/type2-runtime", {"Linux", "Linux", "Linux"}},
    };
    return Lines(all);
}

Entry Version() {
    const std::string newer = FsUpdate::Newer(), problem = FsUpdate::Problem(), now = FsUpdate::Current();
    Entry entry{.key = "version", .name = Words("Version ", "Version ", "Versión ") + now};
    Text& state = entry.texts.emplace_back();
    if (!newer.empty()) {
        entry.mark = Words("Update", "Mise à jour", "Actualizar");
        state = {"", Words("Version ", "La version ", "La versión ") + newer + Words(" is out.", " est sortie.", " ya está disponible."), Tone::Good};
        entry.texts.push_back(Opened(FsUpdate::Page()));
        entry.texts.push_back({"", Words("Close the game before you open the new installer. Your saves and settings stay.", "Fermez le jeu avant d'ouvrir le nouvel installateur. Vos sauvegardes et réglages restent.",
                                         "Cierra el juego antes de abrir el nuevo instalador. Tus partidas y ajustes se conservan.")});
        entry.actions.push_back({Words("Open the download page", "Page de téléchargement", "Página de descarga"), [] {
                                     g_page = FsUpdate::Page();
                                     g_noBrowser = !FsUpdate::OpenPage();
                                     if (g_noBrowser) FsInput::CopyText(g_page);
                                 }});
    } else if (FsUpdate::Looking()) state.text = Words("Looking for a newer one...", "Recherche d'une version plus récente...", "Buscando una más reciente...");
    else if (!problem.empty()) state = {"", problem, Tone::Bad};
    else if (const std::string newest = FsUpdate::Newest(); newest.empty()) state.text = Words("Look whether a newer one is out.", "Regardez si une version plus récente est sortie.", "Mira si hay una más reciente.");
    else if (FsUpdate::IsTestBuild()) state.text = "This is a test build. The newest version is " + newest + ".";
    else state = {"", Words("That is the newest one.", "C'est la plus récente.", "Es la más reciente."), Tone::Good};
    const bool daily = FsUpdate::IsOn();
    entry.texts.push_back({Words("Look once a day: ", "Chercher chaque jour : ", "Buscar cada día: ") + (daily ? Words("on", "oui", "sí") : Words("off", "non", "no")),
                           daily && !FsPrivacy::Accepted() ? Words("Starts once you accept the agreement in Play Online.", "Commence quand vous acceptez l'accord dans Jouer en ligne.",
                                                                   "Empieza cuando aceptes el acuerdo en Jugar en línea.")
                                                           : Words("Asks GitHub for the newest version. Sends nothing about you.", "Demande à GitHub la dernière version. N'envoie rien sur vous.",
                                                                   "Pregunta a GitHub por la última versión. No envía nada sobre ti."),
                           Tone::Soft});
    entry.actions.push_back({Words("Look now", "Chercher maintenant", "Buscar ahora"), FsUpdate::LookNow, {}, true});
    entry.actions.push_back({daily ? Words("Don't look by itself", "Ne plus chercher seul", "No buscar por sí solo") : Words("Look once a day", "Chercher chaque jour", "Buscar cada día"),
                             [daily] { FsUpdate::SetOn(!daily); }, {}, true});
    return entry;
}

std::vector<Entry> General() {
    return {
        Version(),
        {.key = "report",
         .name = Words("Report a problem", "Signaler un problème", "Informar de un problema"),
         .texts = {{"", Words("Makes a file about what went wrong. You see what is in it, and decide whether to send it.",
                              "Crée un fichier sur ce qui n'a pas marché. Vous voyez son contenu et décidez de l'envoyer.",
                              "Crea un archivo sobre lo que falló. Ves su contenido y decides si enviarlo.")}},
         .actions = {{Words("Report a problem", "Signaler un problème", "Informar de un problema"), FsReport::Open}}},
        {.key = "who",
         .name = Words("Who made this?", "Qui a fait ceci ?", "¿Quién hizo esto?"),
         .texts = {{"", Words("Made by Synack, who directed the work. Claude, an AI model made by Anthropic, wrote almost all of the code and made all of our own art.",
                              "Créé par Synack, qui a dirigé le travail. Claude, un modèle d'IA d'Anthropic, a écrit presque tout le code et créé toutes nos images.",
                              "Creado por Synack, que dirigió el trabajo. Claude, un modelo de IA de Anthropic, escribió casi todo el código y creó todas nuestras imágenes.")},
                   {"", Words("Fortune Street is by Nintendo and Square Enix. Suit Yourself is an unofficial fan project, not affiliated with, endorsed by or supported by them.",
                              "Fortune Street est de Nintendo et Square Enix. Suit Yourself est un projet de fan non officiel, sans lien avec eux ni soutien de leur part.",
                              "Fortune Street es de Nintendo y Square Enix. Suit Yourself es un proyecto de fans no oficial, sin relación con ellos ni su apoyo.")}}},
        // The original game stays on the same page as the GPL, so that nobody takes one for the other.
        {.key = "license",
         .name = Words("License", "Licence", "Licencia"),
         .texts = {{Words("Our own work", "Notre travail", "Nuestro trabajo"),
                    Words("Suit Yourself's own code and art are free software under the GNU GPL, version 3, without any warranty. Parts by others keep their own licenses.",
                          "Notre code et nos images sont libres sous la GNU GPL, version 3, sans aucune garantie. Les éléments d'autres auteurs gardent leurs licences.",
                          "Nuestro código y nuestras imágenes son libres bajo la GNU GPL, versión 3, sin ninguna garantía. Lo hecho por otros conserva sus licencias."),
                    Tone::Soft},
                   {Words("The original game", "Le jeu original", "El juego original"),
                    Words("Fortune Street itself isn't covered by that license. It remains under its owners' copyright. The game made from your disc has parts of it, so don't pass it on.",
                          "Fortune Street n'est pas couvert par cette licence et reste protégé par le droit d'auteur de ses propriétaires. Le jeu fait à partir de votre disque en contient des parties : ne le distribuez pas.",
                          "Fortune Street no está cubierto por esa licencia y sigue bajo los derechos de autor de sus propietarios. El juego hecho con tu disco contiene partes de él: no lo distribuyas."),
                    Tone::Soft}}},
    };
}
} // namespace AboutPanel

const Screen& About() {
    using namespace AboutPanel;
    static const FsListPanel::List list{
        .tabs = [] {
            return std::vector<std::string>{Words("About", "À propos", "Información"), Words("Community", "Communauté", "Comunidad"), Words("Downloads", "À télécharger", "Descargas"),
                                            Words("Projects", "Projets", "Proyectos")};
        },
        .entries = [](int tab) { return tab == 0 ? General() : tab == 1 ? Community() : tab == 2 ? Downloads() : Projects(); },
        .help = [] {
            switch (FsListPanel::Tab()) {
            case 1: return Words("The Fortune Street modders who showed the way.", "Les moddeurs de Fortune Street qui ont ouvert la voie.", "Los modders de Fortune Street que abrieron el camino.");
            case 2: return Words("Who made what you can download.", "Qui a fait ce que vous pouvez télécharger.", "Quién hizo lo que puedes descargar.");
            case 3: return Words("What Suit Yourself is built from.", "Ce sur quoi Suit Yourself est construit.", "Sobre qué está construido Suit Yourself.");
            default: return Words("A fan project, made with AI.", "Un projet de fan, fait avec l'IA.", "Un proyecto de fans, hecho con IA.");
            }
        },
        .longTexts = [](int tab) { return tab == 0; }};
    static const Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Help and about", "Aide et à propos", "Ayuda e información"); }, .parent = &OwnMenu(), .icon = 11});
    return screen;
}
} // namespace FsOwnScreens
