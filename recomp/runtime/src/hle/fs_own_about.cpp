// The screen in the game's menus that says which version this is, who made what it is built from, and under which
// license. The README has the same credits: recomp/tests/credits.py checks that both name the same pages.
#include "fs_own_screens.h"

#include <SDL3/SDL_misc.h>

#include <string>
#include <vector>

#include "fs_input.h"
#include "fs_report.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
namespace {
constexpr uint32_t kPeople = 11;    // the picture in the title bar

const Screen& Credits();

// One line of the credits. Choosing it offers the page.
Button Credit(const char* name, std::string help, const char* page) {
    return {name, std::move(help), [name, page] {
                Ask(std::string(name) + "\n" + Words("Open its page in your browser?", "Ouvrir sa page dans votre navigateur ?", "¿Abrir su página en tu navegador?"),
                    [page](bool yes) {
                        if (!yes || SDL_OpenURL(page)) return;
                        FsInput::CopyText(page);
                        Say(Words("No browser could be opened. The page's address is copied, so you can paste it in one.",
                                  "Aucun navigateur n'a pu s'ouvrir. L'adresse de la page est copiée : collez-la dans un navigateur.",
                                  "No se pudo abrir ningún navegador. La dirección está copiada para que la pegues en uno."));
                    });
            }};
}

const Screen& Community() {
    static const Screen screen{
        .title = [] { return Words("Modding community", "Communauté de modding", "Comunidad de mods"); },
        .buttons = [] {
            return std::vector<Button>{
                Credit("Custom Street World Tour", Words("Many of its mods are part of Suit Yourself. Thank you!", "Beaucoup de ses mods sont dans Suit Yourself. Merci !",
                                                         "Muchos de sus mods están en Suit Yourself. ¡Gracias!"),
                       "https://github.com/FortuneStreetModding/CustomStreetWorldTour"),
                Credit("Custom Street Map Manager", Words("Rules and number tables for custom boards.", "Règles et tables pour les plateaux personnalisés.",
                                                          "Reglas y tablas para tableros personalizados."),
                       "https://github.com/FortuneStreetModding/csmm-qt"),
                Credit("Fortune Avenue", Words("The community's board editor, which ours learned from.", "L'éditeur de plateaux de la communauté, dont le nôtre s'inspire.",
                                               "El editor de tableros de la comunidad, del que aprendió el nuestro."),
                       "https://github.com/FortuneStreetModding/fortune-avenue-qt"),
                Credit("FortuneStreetFixes", Words("Documented the limits of large boards.", "A documenté les limites des grands plateaux.",
                                                   "Documentó los límites de los tableros grandes."),
                       "https://github.com/BoIitos/FortuneStreetFixes"),
            };
        },
        .parent = &Credits(),
        .icon = kPeople};
    return screen;
}

const Screen& Downloads() {
    static const Screen screen{
        .title = [] { return Words("Boards, music and textures", "Plateaux, musique et textures", "Tableros, música y texturas"); },
        .buttons = [] {
            return std::vector<Button>{
                Credit("Fortune Street Modding", Words("The boards, by the authors named there.", "Les plateaux, par les auteurs qui y sont nommés.",
                                                       "Los tableros, de los autores que se nombran allí."),
                       "https://fortunestreetmodding.github.io"),
                Credit("nikkums.io", Words("Music and backgrounds of those boards.", "Musique et décors de ces plateaux.", "Música y fondos de esos tableros."),
                       "https://nikkums.io/cswt/"),
                Credit("Faithful UHD Fortune Street", Words("Texture pack by ItsPancho8.", "Pack de textures par ItsPancho8.", "Paquete de texturas de ItsPancho8."),
                       "https://gamebanana.com/mods/691121"),
                Credit("Fortune Street HQ Texture Pack", Words("By Fixed Fun and the Custom Street community.", "Par Fixed Fun et la communauté Custom Street.",
                                                               "De Fixed Fun y la comunidad de Custom Street."),
                       "https://drive.google.com/drive/folders/1MLcVs5P1bBjDxC5Q83Z0Y4tpixnzWMjP"),
            };
        },
        .parent = &Credits(),
        .icon = kPeople};
    return screen;
}

const Screen& Projects() {
    static const Screen screen{
        .title = [] { return Words("Projects and libraries", "Projets et bibliothèques", "Proyectos y bibliotecas"); },
        .buttons = [] {
            const std::string graphics = Words("Graphics.", "Les graphismes.", "Los gráficos."), windows = Words("Draws the tool windows.", "Dessine les fenêtres des outils.", "Dibuja las ventanas de herramientas."),
                              font = Words("A font.", "Une police de caractères.", "Un tipo de letra.");
            return std::vector<Button>{
                Credit("WiiCompiled", Words("Translates and runs the game: the base of it all.", "Traduit et fait tourner le jeu : la base de tout.",
                                            "Traduce y ejecuta el juego: la base de todo."),
                       "https://github.com/patchzyy/Wiicompiled"),
                Credit("Aurora", graphics, "https://github.com/encounter/aurora"),
                Credit("Dawn", graphics, "https://dawn.googlesource.com/dawn"),
                Credit("Dolphin", Words("Replacement fonts, and the original to compare with.", "Les polices de remplacement, et l'original pour comparer.",
                                        "Los tipos de letra de reemplazo y el original para comparar."),
                       "https://github.com/dolphin-emu/dolphin"),
                Credit("Luau", Words("Runs the mods.", "Fait tourner les mods.", "Ejecuta los mods."), "https://luau.org"),
                Credit("Dear ImGui", windows, "https://github.com/ocornut/imgui"),
                Credit("ImGuiColorTextEdit", Words("The mod editor's text box.", "La zone de texte de l'éditeur de mods.", "El cuadro de texto del editor de mods."),
                       "https://github.com/goossens/ImGuiColorTextEdit"),
                Credit("yaml-cpp", Words("Reads board settings.", "Lit les réglages des plateaux.", "Lee los ajustes de los tableros."), "https://github.com/jbeder/yaml-cpp"),
                Credit("NanoSVG", Words("Draws the icons of the board map.", "Dessine les icônes de la carte du plateau.", "Dibuja los iconos del mapa del tablero."), "https://github.com/memononen/nanosvg"),
                Credit("miniz", Words("Unpacks downloads.", "Décompresse les téléchargements.", "Descomprime las descargas."), "https://github.com/richgel999/miniz"),
                Credit("Mbed TLS", Words("Secures connections.", "Sécurise les connexions.", "Protege las conexiones."), "https://github.com/Mbed-TLS/mbedtls"),
                Credit("Inter", font, "https://github.com/rsms/inter"),
                Credit("JetBrains Mono", font, "https://github.com/JetBrains/JetBrainsMono"),
                Credit("Nunito Sans", font, "https://github.com/Fonthausen/NunitoSans"),
                Credit("nod", Words("Reads the disc file during set-up.", "Lit le fichier du disque à l'installation.", "Lee el archivo del disco en la instalación."),
                       "https://github.com/encounter/nod"),
                Credit("llvm-mingw", Words("The compiler of the set-up.", "Le compilateur de l'installation.", "El compilador de la instalación."),
                       "https://github.com/mstorsjo/llvm-mingw"),
                Credit("python-build-standalone", Words("Runs the set-up.", "Fait tourner l'installation.", "Ejecuta la instalación."),
                       "https://github.com/astral-sh/python-build-standalone"),
                Credit("AppImage runtime", Words("Starts the Linux version.", "Démarre la version Linux.", "Inicia la versión de Linux."),
                       "https://github.com/AppImage/type2-runtime"),
            };
        },
        .parent = &Credits(),
        .icon = kPeople};
    return screen;
}

const Screen& Credits() {
    static const Screen screen{
        .title = [] { return Words("Credits", "Crédits", "Créditos"); },
        .buttons = [] {
            return std::vector<Button>{
                {Words("Modding community", "Communauté de modding", "Comunidad de mods"),
                 Words("World Tour and the others who showed the way.", "World Tour et ceux qui ont ouvert la voie.", "World Tour y quienes abrieron el camino."),
                 [] { Open(Community()); }},
                {Words("Boards, music and textures", "Plateaux, musique et textures", "Tableros, música y texturas"),
                 Words("Who made what you can download.", "Qui a fait ce que vous pouvez télécharger.", "Quién hizo lo que puedes descargar."),
                 [] { Open(Downloads()); }},
                {Words("Projects and libraries", "Projets et bibliothèques", "Proyectos y bibliotecas"),
                 Words("What Suit Yourself is built from.", "Ce sur quoi Suit Yourself est construit.", "Sobre qué está construido Suit Yourself."),
                 [] { Open(Projects()); }},
            };
        },
        .parent = &About(),
        .icon = kPeople};
    return screen;
}
} // namespace

const Screen& About() {
    static const Screen screen{
        .title = [] { return Words("Help and about", "Aide et à propos", "Ayuda e información"); },
        .buttons = [] {
            return std::vector<Button>{
                UpdatesButton(About()),
                {Words("Report a problem", "Signaler un problème", "Informar de un problema"),
                 Words("Makes a file about what went wrong. You decide whether to send it.", "Crée un fichier sur ce qui n'a pas marché. Vous décidez de l'envoyer.",
                       "Crea un archivo sobre lo que falló. Tú decides si enviarlo."),
                 FsReport::Open},
                {Words("Credits", "Crédits", "Créditos"),
                 Words("The people and projects behind this.", "Les gens et les projets derrière tout ceci.", "Las personas y los proyectos detrás de esto."),
                 [] { Open(Credits()); }},
                {Words("Who made this?", "Qui a fait ceci ?", "¿Quién hizo esto?"),
                 Words("A fan project, made with AI.", "Un projet de fan, fait avec l'IA.", "Un proyecto de fans, hecho con IA."),
                 [] {
                     Say(Words("Fortune Street is by Nintendo and Square Enix. Suit Yourself is an unofficial fan project, not affiliated with, endorsed by or supported by them.",
                               "Fortune Street est de Nintendo et Square Enix. Suit Yourself est un projet de fan non officiel, sans lien avec eux ni soutien de leur part.",
                               "Fortune Street es de Nintendo y Square Enix. Suit Yourself es un proyecto de fans no oficial, sin relación con ellos ni su apoyo."),
                         [] {
                             Say(Words("Made by Synack, who directed the work. Claude, an AI model made by Anthropic, wrote almost all of the code and made all of our own art.",
                                       "Créé par Synack, qui a dirigé le travail. Claude, un modèle d'IA d'Anthropic, a écrit presque tout le code et créé toutes nos images.",
                                       "Creado por Synack, que dirigió el trabajo. Claude, un modelo de IA de Anthropic, escribió casi todo el código y creó todas nuestras imágenes."));
                         });
                 }},
                {Words("License", "Licence", "Licencia"), Words("Free software.", "Logiciel libre.", "Software libre."),
                 [] {
                     Say(Words("Suit Yourself is free software under the GNU GPL, version 3. It comes without any warranty.",
                               "Suit Yourself est un logiciel libre sous licence GNU GPL, version 3. Il est fourni sans aucune garantie.",
                               "Suit Yourself es software libre bajo la GNU GPL, versión 3. Se ofrece sin ninguna garantía."));
                 }},
            };
        },
        .parent = &OwnMenu(),
        .icon = kPeople};
    return screen;
}
} // namespace FsOwnScreens
