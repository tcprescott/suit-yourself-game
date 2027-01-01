// The settings of Suit Yourself on screens in the game's own style: what the main menu's "Options" opens, and what a
// match has of it. They are the settings of the menu bar (fs_settings.h, fs_menu_items.cpp), so both show the same.
#include "fs_own_screens.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "fs_chatter.h"
#include "fs_game_hold.h"
#include "fs_input.h"
#include "fs_list_panel.h"
#include "fs_match_log.h"
#include "fs_menu.h"
#include "fs_original_options.h"
#include "fs_party.h"
#include "fs_party_join.h"
#include "fs_quick_chat.h"
#include "fs_report.h"
#include "fs_seats.h"
#include "fs_settings.h"
#include "fs_speed.h"
#include "fs_trades.h"
#include "fs_unlock.h"

namespace FsOwnScreens {
using namespace FsGameMenu;
using FsChatter::Chat;
namespace {

constexpr uint32_t kWrench = 10;

std::string OnOff(bool on) { return on ? Words("on", "oui", "sí") : Words("off", "non", "no"); }

// A setting of the menu bar that is on or off, in a match's list and on a panel.
Button Toggle(std::string name, FsMenu::Item (*item)()) {
    return {std::move(name) + OnOff(item().mark == FsMenu::Item::Mark::Check), "", {}, [item](int) { item().run(); }};
}
Button FromMenu(std::string name, std::string help, FsMenu::Item (*item)()) {
    return Switch(std::move(name), std::move(help), item().mark == FsMenu::Item::Mark::Check, [item](bool) { item().run(); });
}

// The choices of the menu bar are in English.
std::string ChoiceName(const std::string& label) {
    const std::string name = FsMenu::PlainLabel(label);
    if (name == "Auto (window size)") return Words("as the window", "comme la fenêtre", "como la ventana");
    if (name == "Native (1x)") return Words("original", "d'origine", "original");
    if (name == "Default") return Words("original", "d'origine", "original");
    if (name.starts_with("My monitor")) return Words("my screen", "mon écran", "mi pantalla") + name.substr(10);
    return name;
}

int Chosen(const FsMenu::Item& menu) {
    return static_cast<int>(std::ranges::find(menu.items, FsMenu::Item::Mark::Bullet, &FsMenu::Item::mark) - menu.items.begin());
}
void Choose(FsMenu::Item (*menu)(), int to) {
    if (const FsMenu::Item item = menu(); to >= 0 && static_cast<size_t>(to) < item.items.size()) item.items[static_cast<size_t>(to)].run();
}

// One with a few choices, and one with too many to show.
Button Pick(std::string name, std::string help, FsMenu::Item (*menu)()) {
    const FsMenu::Item now = menu();
    std::vector<std::string> choices;
    for (const FsMenu::Item& item : now.items) choices.push_back(ChoiceName(item.label));
    return Choice(std::move(name), std::move(help), std::move(choices), Chosen(now), [menu](int to) { Choose(menu, to); });
}
Button Step(std::string name, std::string help, FsMenu::Item (*menu)()) {
    const FsMenu::Item now = menu();
    const int count = static_cast<int>(now.items.size()), at = Chosen(now);
    return Amount(std::move(name), std::move(help), at < count ? ChoiceName(now.items[static_cast<size_t>(at)].label) : "-",
                  [menu, count, at](int step) { Choose(menu, at >= count ? 0 : step == 0 ? (at + 1) % count : std::clamp(at + step, 0, count - 1)); });
}

std::string Times(FsSpeed::What what) {
    const int value = FsSpeed::Get(what);
    return value == 1 ? Words("original", "d'origine", "original") : std::to_string(value) + "x";
}

const Screen& Sound();
const Screen& Matches();
const Screen& ControlsTab();
const Screen& Controls();
std::vector<const Screen*> Tabs() { return {&Picture(), &Sound(), &Speed(), &Matches(), &ControlsTab()}; }
std::string Heading() { return Words("Options", "Options", "Opciones"); }

} // namespace

const Screen& Picture() {
    static const Screen screen{
        .title = [] { return Words("Graphics", "Graphismes", "Gráficos"); },
        .buttons = [] {
            return std::vector<Button>{
                FromMenu(Words("Full screen", "Plein écran", "Pantalla completa"),
                         Words("Fills the whole screen.", "Remplit tout l'écran.", "Ocupa toda la pantalla."), settings_overlay::FullScreenItem),
                Step(Words("Resolution", "Résolution", "Resolución"),
                     Words("Higher is sharper, but needs a faster computer.", "Plus haut, c'est plus net, mais plus lourd.",
                           "Más alta es más nítida, pero pide más al ordenador."), settings_overlay::ResolutionMenu),
                FromMenu(Words("Keep aspect ratio", "Garder le format", "Mantener formato"),
                         Words("Black bars instead of a stretched image.", "Des bandes noires plutôt qu'une image étirée.",
                               "Bandas negras en vez de una imagen estirada."), settings_overlay::KeepAspectItem),
                Pick(Words("Aspect ratio", "Format", "Formato"),
                     Words("Changes when you start the game again.", "Change au prochain démarrage du jeu.", "Cambia al volver a iniciar el juego."),
                     settings_overlay::AspectRatioMenu),
                Link(Words("Texture packs", "Packs de textures", "Texturas"),
                     Words("Sharper graphics, made by other players.", "Des graphismes plus nets, faits par des joueurs.",
                           "Gráficos más nítidos, hechos por jugadores."), Words("Choose", "Choisir", "Elegir"), [] { Open(TexturePacks()); }),
            };
        },
        .icon = kWrench,
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

namespace {
// ---- controls ----

int g_action = 0;    // the one whose keys are on screen

std::string ActionLabel(int action) {
    const std::string name = FsInput::ActionName(action);
    if (name == "up") return Words("Up", "Haut", "Arriba");
    if (name == "down") return Words("Down", "Bas", "Abajo");
    if (name == "left") return Words("Left", "Gauche", "Izquierda");
    if (name == "right") return Words("Right", "Droite", "Derecha");
    if (name == "a") return Words("OK, roll the die", "OK, lancer le dé", "OK, tirar el dado");
    if (name == "b") return Words("Back", "Retour", "Atrás");
    if (name == "one") return Words("Next shop", "Boutique suivante", "Tienda siguiente");
    if (name == "two") return Words("Previous shop", "Boutique précédente", "Tienda anterior");
    if (name == "minus") return Words("View board, take off", "Voir le plateau, enlever", "Ver el tablero, quitar");
    if (name == "plus") return Words("Rules, stock info", "Règles, infos actions", "Reglas, info de acciones");
    if (name == "friends") return Words("With friends, play alone", "Avec des amis, jouer seul", "Con amigos, jugar solo");
    if (name == "phone_code") return Words("Code for phones", "Code pour téléphones", "Código para móviles");
    return name;
}

std::vector<FsListPanel::Entry> KeyLines() {
    const bool waiting = FsInput::Capturing();
    std::vector<FsListPanel::Entry> lines;
    for (int i = 0; i < FsInput::ActionCount(); ++i) {
        const auto keys = FsInput::KeysOf(i);
        FsListPanel::Entry line{.key = FsInput::ActionName(i), .name = ActionLabel(i)};
        for (const std::string& key : keys) line.under += (line.under.empty() ? "" : ", ") + key;
        for (size_t key = 0; key < keys.size() && key < 3; ++key) line.mark += (key == 0 ? "" : ", ") + keys[key];
        if (keys.size() > 3) line.mark += "...";
        if (waiting && g_action == i) {
            line.texts = {{"", Words("Press a key or button", "Appuyez sur une touche", "Pulsa una tecla o un botón"), FsListPanel::Tone::Good},
                          {"", Words("If it does something else now, it stops doing that.", "Si elle sert déjà ailleurs, elle change de rôle.", "Si ya hace otra cosa, dejará de hacerla.")},
                          {"", Words("Delete or ten seconds of waiting changes nothing.", "Suppr ou dix secondes d'attente : rien ne change.", "Supr o esperar diez segundos: no cambia nada.")}};
        } else {
            // The last one has to stay, or nothing does this any more.
            line.texts.push_back({"", keys.size() == 1 ? Words("To replace its key, add another first. Then you can remove this one.", "Pour changer sa touche, ajoutez-en une autre d'abord, puis enlevez celle-ci.",
                                                               "Para cambiar su tecla, añade otra antes. Luego puedes quitar esta.")
                                                       : Words("Choose one of these to remove it.", "Choisissez-en une pour l'enlever.", "Elige una para quitarla.")});
            line.actions.push_back({Words("Add a key or button", "Ajouter une touche", "Añadir tecla o botón"), [i] {
                                        g_action = i;
                                        FsInput::Capture(i);
                                    }});
            for (size_t key = 0; key < keys.size() && keys.size() > 1; ++key)
                line.actions.push_back({keys[key], [i, key] { FsInput::RemoveKey(i, static_cast<int>(key)); }, Words("Remove?", "Enlever ?", "¿Quitar?"), true});
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

const Screen& Controls() {
    static const FsListPanel::List list{
        .entries = [](int) { return KeyLines(); },
        .below = [] {
            return std::vector<FsListPanel::Action>{{Words("Original keys", "Touches d'origine", "Teclas originales"), FsInput::UseDefaultKeys,
                                                     Words("Really undo all your changes?", "Vraiment tout annuler ?", "¿Deshacer todos tus cambios?")}};
        },
        .help = [] { return Words("Which keys and buttons do what.", "Quelles touches font quoi.", "Qué hace cada tecla y botón."); },
        .busy = FsInput::Capturing};
    static const Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Keys and buttons", "Touches", "Teclas"); },
                                                                .parent = &ControlsTab(),
                                                                .back = [] { if (!FsInput::Capturing()) BackTo(ControlsTab()); },
                                                                .icon = kWrench});
    return screen;
}

const Screen& Matches() {
    static const Screen screen{
        .title = [] { return Words("Match", "Partie", "Partida"); },
        .buttons = [] {
            const int limit = FsTrades::Limit();
            const Chat chat = FsChatter::Get();
            return std::vector<Button>{
                Choice(Words("Chat speed", "Discussions", "Charla"),
                       Words("Whether the characters talk during a match.", "Si les personnages parlent pendant la partie.",
                             "Si los personajes hablan durante la partida."),
                       {Words("Normal", "Normale", "Normal"), Words("Fast", "Rapide", "Rápida"), Words("No chat", "Aucune", "Sin charla")},
                       static_cast<int>(chat), [](int to) { FsChatter::Set(static_cast<Chat>(to)); }),
                Switch(Words("Everything unlocked", "Tout débloqué", "Todo desbloqueado"),
                                   Words("All boards and characters from the start.", "Tous les plateaux et personnages dès le début.",
                                         "Todos los tableros y personajes desde el principio."), FsUnlock::Everything(), FsUnlock::Set),
                Amount(Words("Trade offers", "Offres d'échange", "Ofertas"),
                       Words("How often you may ask the same player in one turn.", "Combien de fois par tour au même joueur.",
                             "Cuántas veces por turno al mismo jugador."),
                       limit == 0 ? Words("No limit", "Sans limite", "Sin límite") : std::to_string(limit) + Words(" a turn", " par tour", " por turno"),
                       [](int step) {
                           const int now = FsTrades::Limit();
                           FsTrades::Set(step == 0 ? (now + 1) % (FsTrades::kMost + 1) : std::clamp(now + step, 0, FsTrades::kMost));
                       }),
                Switch(Words("Patient computers", "Ordinateurs patients", "Rivales pacientes"),
                                   Words("They wait 5 turns before they offer you another trade.", "Ils attendent 5 tours avant une nouvelle offre.",
                                         "Esperan 5 turnos antes de otra oferta."), FsSeats::ComputersWait(), FsSeats::SetComputersWait),
                Switch(Words("Record matches", "Enregistrer les parties", "Grabar partidas"),
                                   Words("Keeps a log of each match, to read or watch again.", "Garde un journal de chaque partie, à revoir.",
                                         "Guarda un registro de cada partida, para volver a verla."), MatchLog::IsOn(), MatchLog::SetOn),
            };
        },
        .icon = kWrench,
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

const Screen& Sound() {
    static const Screen screen{
        .title = [] { return Words("Sound", "Son", "Sonido"); },
        .buttons = [] {
            const std::vector<std::string> levels{"0", "1", "2", "3", "4"};
            return std::vector<Button>{
                Slider(Words("Overall volume", "Volume général", "Volumen general"),
                       Words("How loud the whole game is.", "Le volume de tout le jeu.", "El volumen de todo el juego."),
                       settings_overlay::Volume(), settings_overlay::SetVolume),
                Choice(Words("Music volume", "Musique", "Música"), Words("How loud the music is.", "Le volume de la musique.", "El volumen de la música."),
                       levels, FsOriginalOptions::Music(), FsOriginalOptions::SetMusic),
                Choice(Words("Sound effects volume", "Effets sonores", "Efectos"),
                       Words("How loud everything else is.", "Le volume de tout le reste.", "El volumen de todo lo demás."),
                       levels, FsOriginalOptions::Effects(), FsOriginalOptions::SetEffects),
                FromMenu(Words("Mute", "Muet", "Silencio"), Words("No sound at all.", "Aucun son.", "Sin ningún sonido."), settings_overlay::MuteItem),
            };
        },
        .icon = kWrench,
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

const Screen& ControlsTab() {
    static const Screen screen{
        .title = [] { return Words("Controls", "Commandes", "Controles"); },
        .buttons = [] {
            return std::vector<Button>{
                Link(Words("Keys and buttons", "Touches", "Teclas"),
                     Words("Choose the keys and buttons.", "Choisissez les touches et les boutons.", "Elige las teclas y los botones."),
                     Words("Choose", "Choisir", "Elegir"), [] { Open(Controls()); }),
            };
        },
        .icon = kWrench,
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

// The game's own frames, and above that pictures drawn in between for faster screens.
Button FramesPerSecond() {
    using FsSpeed::What;
    const FsMenu::Item rates = settings_overlay::FrameRateMenu();    // the first is none in between
    const int count = static_cast<int>(rates.items.size()) + 1, own = FsSpeed::Get(What::Pictures), rate = Chosen(rates);
    const int at = rate > 0 && rate < count - 1 ? rate + 1 : own >= 60 ? 1 : 0;
    return Amount(Words("Frames per second", "Images par seconde", "Imágenes/segundo"),
                  Words("More looks smoother; 30 is the original. The speed stays the same.",
                        "Plus il y en a, plus c'est fluide ; 30 est l'original. La vitesse reste la même.",
                        "Más es más fluido; 30 es el original. La velocidad no cambia."),
                  at == 0 ? "30" : at == 1 ? "60" : ChoiceName(rates.items[static_cast<size_t>(at - 1)].label), [count, at](int step) {
                      const int to = step == 0 ? (at + 1) % count : std::clamp(at + step, 0, count - 1), wanted = to == 0 ? 30 : 60;
                      if (FsSpeed::Get(What::Pictures) != wanted) FsSpeed::Next(What::Pictures, wanted == 60 ? 1 : -1);
                      Choose(settings_overlay::FrameRateMenu, std::max(0, to - 1));
                  });
}

Button FastForward(std::string label, std::string help, FsSpeed::What what) {
    return Choice(std::move(label), std::move(help), {Words("Off", "Non", "No"), "2x", "3x"}, FsSpeed::Get(what) - 1,
                  [what](int to) {
                      while (FsSpeed::Get(what) != to + 1) FsSpeed::Next(what, to + 1 > FsSpeed::Get(what) ? 1 : -1);
                  });
}
} // namespace

const Screen& Speed() {
    using FsSpeed::What;
    static const Screen screen{
        .title = [] { return Words("Speed", "Vitesse", "Velocidad"); },
        .buttons = [] {
            return std::vector<Button>{
                Choice(Words("Pace of play", "Rythme du jeu", "Ritmo de juego"),
                       Words("The original's game speed: shorter messages and moves.", "La vitesse d'origine : messages et mouvements plus courts.",
                             "La velocidad original: mensajes y movimientos más cortos."),
                       {Words("Normal", "Normal", "Normal"), Words("Fast", "Rapide", "Rápido"), Words("A blur!", "Éclair !", "¡Volando!")},
                       FsOriginalOptions::Pace(), FsOriginalOptions::SetPace),
                FastForward(Words("Fast-forward: match", "Accéléré : partie", "Avance: partida"),
                            Words("Runs a match faster. Auctions and arcade games keep their speed.",
                                  "Accélère les parties. Les enchères et les jeux d'arcade gardent leur vitesse.",
                                  "Acelera las partidas. Las subastas y los minijuegos mantienen su velocidad."), What::Match),
                FastForward(Words("Fast-forward: menus", "Accéléré : menus", "Avance: menús"),
                            Words("Runs the menus faster.", "Accélère les menus.", "Acelera los menús."), What::Menus),
                FramesPerSecond(),
                FromMenu(Words("Show frames/second", "Afficher images/s", "Mostrar imágenes/s"),
                         Words("In a corner of the screen.", "Dans un coin de l'image.", "En una esquina de la imagen."), settings_overlay::ShowFpsItem),
            };
        },
        .icon = kWrench,
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

// The options are the tabs of one panel, and this is the one that shows first.
const Screen& Options() { return Picture(); }

namespace {
const Screen& QuickChatInMatch() {
    static const Screen screen{.title = QuickChat::ScreenTitle, .buttons = QuickChat::ScreenButtons, .parent = &InMatch()};
    return screen;
}
const Screen& PhonesInMatch() {
    static const Screen screen{
        .title = [] { return Words("Phones", "Téléphones", "Móviles"); },
        .buttons = [] {
            std::vector<Button> all{{FsParty::ShowsCode() ? Words("Hide the QR code", "Masquer le code QR", "Ocultar el código QR") : Words("Show the QR code", "Afficher le code QR", "Mostrar el código QR"), "",
                                     [] { FsParty::ShowCode(!FsParty::ShowsCode()); }}};
            const FsParty::Room room = FsParty::Look();
            all.push_back({Words("New phones can join: ", "Nouveaux téléphones : ", "Pueden entrar móviles: ") + (room.shut ? Words("no", "non", "no") : Words("yes", "oui", "sí")), "",
                           [shut = room.shut] { FsParty::LetNewPhones(shut); }});
            for (int i = 0; i < 4; ++i) {
                const auto& place = room.places[static_cast<size_t>(i)];
                if (!place.taken) continue;
                all.push_back({Words("Remove ", "Retirer ", "Quitar a ") + place.name, "", [i, name = place.name] {
                                   Ask(Words("Remove this phone? The keyboard plays for this player then.", "Retirer ce téléphone ? Le clavier jouera pour ce joueur.", "¿Quitar este móvil? El teclado jugará por este jugador."),
                                       [i, name](bool yes) { if (yes && FsParty::Look().places[static_cast<size_t>(i)].name == name) FsParty::RemovePhone(i); });
                               }});
            }
            return all;
        },
        .parent = &InMatch()};
    return screen;
}
} // namespace

const Screen& InMatch() {
    static const Screen screen{
        .title = [] { return std::string("Suit Yourself"); },
        .buttons = [] {
            using FsSpeed::What;
            std::vector<Button> all{
                {Words("Pause", "Pause", "Pausa"), "", GameHold::PauseUntilPress},
                {Words("Match speed: ", "Vitesse : ", "Velocidad: ") + Times(What::Match), "", {}, [](int step) { FsSpeed::Next(What::Match, step); }},
                {Words("Volume: ", "Volume : ", "Volumen: ") + std::to_string(settings_overlay::Volume()) + "%", "", {}, [](int step) {
                     const int now = settings_overlay::Volume();
                     settings_overlay::SetVolume(step == 0 ? (now >= 100 ? 0 : now / 10 * 10 + 10) : std::clamp((now + (step > 0 ? 0 : 9)) / 10 * 10 + step * 10, 0, 100));
                 }},
                Toggle(Words("Mute: ", "Muet : ", "Silencio: "), settings_overlay::MuteItem),
                Toggle(Words("Full screen: ", "Plein écran : ", "Pantalla completa: "), settings_overlay::FullScreenItem),
                {Words("Report a problem", "Signaler un problème", "Informar de un problema"), "", FsReport::Open},
            };
            if (FsParty::On() && FsPartyJoin::WithFriends()) all.insert(all.begin() + 1, {Words("Phones", "Téléphones", "Móviles"), "", [] { Open(PhonesInMatch()); }});
            if (QuickChat::Ready()) all.insert(all.begin() + 1, {QuickChat::ScreenTitle(), "", [] { Open(QuickChatInMatch()); }});
            return all;
        }};
    return screen;
}
} // namespace FsOwnScreens
