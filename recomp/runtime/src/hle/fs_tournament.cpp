// The tournament screens. Each preset is a match setup (libs/matchsetup) in the "tournaments" folder beside
// Config.toml, and goes by the name of its file, so renaming the file renames it.
#include "fs_tournament.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <system_error>

#include "boardfile/io.h"
#include "custom_boards.h"
#include "fs_guest.h"
#include "fs_list_panel.h"
#include "fs_match_setup.h"
#include "fs_mods.h"
#include "fs_own_screens.h"
#include "fs_trades.h"
#include "fs_turn_limit.h"
#include "runtime_config.h"

namespace fs = std::filesystem;

namespace FsTournament {
using namespace FsGameMenu;
using namespace matchsetup;
namespace {

constexpr uint32_t kPlayers = 0x1E;    // where Free Play begins: how many people play

fs::path Folder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "tournaments"; }
fs::path FileOf(const std::string& name) { return Folder() / RuntimeConfigFile::PathFromUtf8(name + ".yaml"); }

// The one that is shown or being made, and the name of its file, which is empty while it has none.
Setup g_setup;
std::string g_name;

ReadResult Load(const std::string& name) {
    std::error_code error;
    const auto size = fs::file_size(FileOf(name), error);
    if (error || size > kMostBytes) return {std::nullopt, error ? "it can't be read" : "the file is too big"};
    std::ifstream file(FileOf(name), std::ios::binary);
    ReadResult result = read({std::istreambuf_iterator<char>(file), {}});
    if (result.setup) result.setup->name = name;
    return result;
}

std::vector<std::string> Names() {
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(Folder(), error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".yaml") names.push_back(RuntimeConfigFile::PathToUtf8(it->path().stem()));
    std::sort(names.begin(), names.end());
    return names;
}

// ---- in words ----

std::string RulesText(Rules rules) {
    return rules == Rules::Easy ? Words("Easy Rules", "Règles simples", "Reglas sencillas")
                                : Words("Standard Rules", "Règles standard", "Reglas normales");
}
std::string ModsText(size_t count) {
    return count == 0 ? Words("no mods", "sans mods", "sin mods") : std::to_string(count) + (count == 1 ? " mod" : " mods");
}
// The first bytes of a text, without half a letter at the end.
std::string Start(const std::string& text, size_t size) {
    if (text.size() <= size) return text;
    while (size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0u) == 0x80u) --size;
    return text.substr(0, size);
}
std::string CantUse(const std::string& why) {
    return Words("This preset can't be used: ", "Ce réglage est inutilisable : ", "No se puede usar: ") + why;
}

// ---- choosing an amount ----

struct Amount {
    std::string title, usual;                  // `usual` is the button that goes back to what the board has
    std::function<int()> get;
    std::function<void(std::optional<int>)> set;    // nothing is the usual one
};
Amount g_amount;

const Screen& Editor();

const Screen& AmountScreen() {
    static const Screen screen{
        .title = [] { return g_amount.title; },
        .buttons = [] {
            const auto change = [](int by) {
                return Button{(by > 0 ? "+" : "") + std::to_string(by), "",
                              [by] { g_amount.set(std::clamp(g_amount.get() + by, 100, 999900)); }};
            };
            return std::vector<Button>{change(1000), change(-1000), change(100), change(-100),
                                       {g_amount.usual, "", [] { g_amount.set(std::nullopt); }},
                                       {Words("Take ", "Choisir ", "Elegir ") + std::to_string(g_amount.get()), "", [] { Back(); }}};
        },
        .parent = &Editor()};
    return screen;
}

// ---- choosing the board ----

int UsualTarget() {
    if (!g_setup.customBoard) return FsMatchSetup::UsualTarget(g_setup.rules, g_setup.board);
    const auto board = boardfile::readSettings(g_setup.customBoard->settings);
    return board.settings ? board.settings->targetAmount : 10000;
}
int UsualCash() {
    if (!g_setup.customBoard) return FsMatchSetup::UsualCash(g_setup.rules, g_setup.board);
    const auto board = boardfile::readSettings(g_setup.customBoard->settings);
    return board.settings ? board.settings->initialCash : 1500;
}

// The whole board goes in the preset, so that nobody has to look for it. Music and pictures stay out: they are big,
// and the match is the same without.
void Take(CustomBoards::Listed board) {
    g_setup.customBoard = FsMatchSetup::Whole(std::move(board.settings), board.layouts);
}

// A list of boards has whole boards in it, so it isn't made anew in every frame.
const std::vector<CustomBoards::Listed>& OwnBoards() {
    using Clock = std::chrono::steady_clock;
    static std::vector<CustomBoards::Listed> all;
    static std::optional<Clock::time_point> read;
    if (const auto now = Clock::now(); !read || now - *read > std::chrono::seconds(5)) {
        read = now;
        all = CustomBoards::List();
    }
    return all;
}

std::vector<FsListPanel::Entry> BoardLines(int tab) {
    std::vector<FsListPanel::Entry> lines;
    const auto add = [&](std::string key, std::string name, int target, bool chosen, std::string more, std::function<void()> take) {
        lines.push_back({.key = std::move(key),
                         .name = std::move(name),
                         .mark = chosen ? Words("Chosen", "Choisi", "Elegido") : std::string(),
                         .texts = {{Words("Usual target", "Objectif habituel", "Objetivo normal"), std::to_string(target), FsListPanel::Tone::Soft}, {"", std::move(more)}},
                         .actions = {{Words("Choose", "Choisir", "Elegir"), [take = std::move(take)] {
                                          take();
                                          g_setup.target = UsualTarget();
                                          g_setup.cash.reset();
                                          Back();
                                      }}}});
    };
    if (tab == 0) {
        for (size_t i = 0; i < boardNames().size(); ++i) {
            const int board = static_cast<int>(i);
            add(boardNames()[i], boardNames()[i], FsMatchSetup::UsualTarget(g_setup.rules, board), !g_setup.customBoard && g_setup.board == board, "", [board] {
                g_setup.board = board;
                g_setup.customBoard.reset();
            });
        }
        return lines;
    }
    const auto rules = g_setup.rules == Rules::Easy ? boardfile::RuleSet::Easy : boardfile::RuleSet::Standard;
    for (size_t i = 0; i < OwnBoards().size(); ++i) {
        const CustomBoards::Listed& board = OwnBoards()[i];
        if (board.settings.rules != rules) continue;
        add(std::to_string(i), boardfile::textFor(board.settings.name, FsGuest::Language()), board.settings.targetAmount, false, Words("The preset will include this board.", "Le réglage contiendra ce plateau.", "Este tablero irá incluido."), [i] { if (i < OwnBoards().size()) Take(OwnBoards()[i]); });
    }
    return lines;
}

const Screen& Boards() {
    static const FsListPanel::List list{
        .tabs = [] { return std::vector<std::string>{Words("Original", "Originaux", "Originales"), Words("Custom", "Personnalisés", "Propios")}; },
        .entries = BoardLines,
        .help = [] { return g_setup.rules == Rules::Easy ? Words("Boards for the Easy Rules.", "Plateaux pour les règles simples.", "Tableros para las reglas sencillas.")
                                                        : Words("Boards for the Standard Rules.", "Plateaux pour les règles standard.", "Tableros para las reglas normales."); },
        .empty = [](int) { return Words("You have no custom boards for these rules.", "Vous n'avez pas de plateau pour ces règles.", "No tienes tableros para estas reglas."); }};
    static const Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return Words("Choose a board", "Choisissez un plateau", "Elige un tablero"); }, .parent = &Editor()});
    return screen;
}

// ---- making one ----

void ShowPreset(const std::string& name);    // in the list

void Save() {
    std::error_code error;
    fs::create_directories(Folder(), error);
    std::string name = g_name;
    if (name.empty()) {
        std::string board = Start(FsMatchSetup::BoardName(g_setup), 40);
        while (!board.empty() && !isPlainName(board)) {    // letters that a file name can't have, or half a letter
            const size_t bad = board.find_first_of("/\\:*?\"<>|\n\t\r");
            board.erase(bad == std::string::npos ? board.size() - 1 : bad, 1);
        }
        name = (board.empty() ? "Tournament" : board) + " " + std::to_string(g_setup.target);
        const std::string first = name;
        for (int i = 2; fs::exists(FileOf(name), error); ++i) name = first + " (" + std::to_string(i) + ")";
    }
    g_setup.name = name;
    if (const std::string problem = check(g_setup); !problem.empty()) {
        Say(CantUse(problem));
        return;
    }
    const std::string text = write(g_setup);
    // Next to it first, so that a full disk doesn't cost the old one.
    const fs::path file = FileOf(name), fresh = Folder() / RuntimeConfigFile::PathFromUtf8(name + ".new");
    bool saved = false;
    {
        std::ofstream out(fresh, std::ios::binary);
        out << text;
        saved = static_cast<bool>(out.flush());
    }
    if (saved) fs::rename(fresh, file, error);
    if (!saved || error) {
        Say(Words("The preset could not be saved.", "Le réglage n'a pas pu être enregistré.", "No se pudo guardar."));
        return;
    }
    g_name = name;
    Say(Words("Saved. To share it, send this file from the \"tournaments\" folder:\n",
              "Enregistré. Pour le partager, envoyez ce fichier du dossier « tournaments » :\n",
              "Guardado. Para compartirlo, envía este archivo de la carpeta \"tournaments\":\n") + name + ".yaml",
        [name] { ShowPreset(name); });
}

// Three or four choices as they are numbered in the setup.
template <class Enum>
Button Pick(std::string label, std::string help, std::vector<std::string> choices, Enum& value) {
    return Choice(std::move(label), std::move(help), std::move(choices), static_cast<int>(value), [&value](int to) { value = static_cast<Enum>(to); });
}

// An amount of money: left and right go to the next thousand, and OK leads to the smaller steps.
Button Money(Amount amount, std::string help) {
    const std::string label = amount.title;
    return FsGameMenu::Amount(label, std::move(help), std::to_string(amount.get()), [amount](int by) {
        const int now = amount.get();
        amount.set(std::clamp(by > 0 ? now / 1000 * 1000 + 1000 : (now + 999) / 1000 * 1000 - 1000, 100, 999900));
    }, [amount] {
        g_amount = amount;
        Open(AmountScreen());
    });
}

const Screen& Rest();
const Screen& Limits();
const Screen& ModsTab();
std::vector<const Screen*> Tabs() { return {&Editor(), &Rest(), &Limits(), &ModsTab()}; }
std::string Heading() {
    return g_name.empty() ? Words("New tournament preset", "Nouveau réglage de tournoi", "Nuevo ajuste de torneo") : g_name;
}
Button SaveButton() {
    return {Words("Save", "Enregistrer", "Guardar"), Words("Makes the file that you can share.", "Crée le fichier à partager.", "Crea el archivo para compartir."),
            [] { Save(); }};
}

const Screen& Editor() {
    static const Screen screen{
        .title = [] { return Words("Match", "Partie", "Partida"); },
        .buttons = [] {
            return std::vector<Button>{
                Choice(Words("Rules", "Règles", "Reglas"),
                       Words("Changes the rules, and takes a board made for them.", "Change les règles, et prend un plateau adapté.",
                             "Cambia las reglas y el tablero."),
                       {Words("Easy", "Simples", "Sencillas"), Words("Standard", "Standard", "Normales")}, g_setup.rules == Rules::Standard ? 1 : 0,
                       [](int to) {
                           g_setup.rules = to == 1 ? Rules::Standard : Rules::Easy;
                           g_setup.customBoard.reset();
                           g_setup.cash.reset();
                           g_setup.vacantPlots = VacantPlots::None;
                           g_setup.target = UsualTarget();
                       }),
                Link(Words("Board", "Plateau", "Tablero"),
                     Words("The board that everyone plays on.", "Le plateau de la partie.", "El tablero de la partida."),
                     FsMatchSetup::BoardName(g_setup), [] { Open(Boards()); }),
                Money({Words("Target", "Objectif", "Objetivo"), Words("As usual", "Comme d'habitude", "Lo normal"),
                       [] { return g_setup.target; }, [](std::optional<int> value) { g_setup.target = value ? *value : UsualTarget(); }},
                      Words("The net worth that wins the match. OK for exact amounts.", "La fortune à atteindre. OK pour un montant précis.",
                            "El patrimonio con el que se gana. OK para un importe exacto.")),
                Money({Words("Ready cash", "Liquide", "Efectivo"), Words("As usual", "Comme d'habitude", "Lo normal"),
                       [] { return g_setup.cash.value_or(UsualCash()); }, [](std::optional<int> value) { g_setup.cash = value; }},
                      Words("The money that everyone starts with. OK for exact amounts.", "L'argent de départ. OK pour un montant précis.",
                            "El dinero inicial de cada uno. OK para un importe exacto.")),
                Choice(Words("Match speed", "Vitesse", "Velocidad"),
                       Words("How fast the match plays for everyone.", "La vitesse de la partie pour tous.", "La velocidad de la partida para todos."),
                       {Words("Normal", "Normale", "Normal"), "2x", "3x"}, g_setup.speed - 1, [](int to) { g_setup.speed = to + 1; }),
                SaveButton(),
            };
        },
        .parent = &List(),
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

const Screen& Rest() {
    static const Screen screen{
        .title = [] { return Words("Rules", "Règles", "Reglas"); },
        .buttons = [] {
            std::vector<Button> buttons{
                Choice(Words("Bankruptcies", "Faillites", "Bancarrotas"),
                       Words("How many end the match.", "Combien mettent fin à la partie.", "Cuántas acaban la partida."),
                       {"1", "2", "3"}, g_setup.bankruptcies - 1, [](int to) { g_setup.bankruptcies = to + 1; }),
                Pick(Words("Turn order", "Ordre", "Orden"),
                     Words("By the number machines, or as the characters were picked.", "Au tirage, ou dans l'ordre de choix des personnages.",
                           "Por sorteo, o según se eligieron los personajes."),
                     {Words("Drawn", "Tiré au sort", "Por sorteo"), Words("As picked", "Ordre de choix", "Por elección")}, g_setup.turnOrder),
                Pick(Words("Arcade", "Arcade", "Recreativos"),
                     Words("Which games the arcade has.", "Les jeux de la salle d'arcade.", "Los juegos que hay."),
                     {Words("All games", "Tous les jeux", "Todos"), "Round the Blocks"}, g_setup.arcade),
                Switch(Words("Computer trades", "Offres ordinateur", "Ofertas consola"),
                       Words("Whether computer players offer to trade or buy shops.", "Si l'ordinateur propose d'échanger ou d'acheter.",
                             "Si los jugadores de la consola ofrecen tratos."),
                       g_setup.computerTrades, [](bool on) { g_setup.computerTrades = on; }),
            };
            if (g_setup.rules == Rules::Standard)
                buttons.push_back(Pick(Words("Vacant plots", "Terrains vides", "Solares"),
                                       Words("How many shops start as vacant plots.", "Combien de boutiques sont des terrains vides.",
                                             "Cuántas tiendas empiezan como solares."),
                                       {Words("As usual", "Normal", "Lo normal"), Words("A few", "Peu", "Pocos"), Words("Half", "Moitié", "Mitad"),
                                        Words("All", "Tous", "Todos")}, g_setup.vacantPlots));
            buttons.push_back(SaveButton());
            return buttons;
        },
        .parent = &List(),
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

const Screen& Limits() {
    static const Screen screen{
        .title = [] { return Words("Limits", "Limites", "Límites"); },
        .buttons = [] {
            return std::vector<Button>{
                FsGameMenu::Amount(Words("Time for a turn", "Temps par tour", "Tiempo por turno"),
                                   Words("Online only. When it's up, the computer finishes the turn.", "En ligne : ensuite, l'ordinateur finit le tour.",
                                         "En línea: después, el ordenador termina el turno."),
                                   OnlineTimer::LimitText(g_setup.moveSeconds), [](int by) { g_setup.moveSeconds = OnlineTimer::NextChoice(OnlineTimer::kChoices, g_setup.moveSeconds, by); }),
                FsGameMenu::Amount(Words("Extra time", "Temps en plus", "Tiempo extra"),
                                   Words("Added when a player's time is up. Everyone starts with one.", "Ajouté une fois le temps écoulé. Chacun en a un au début.",
                                         "Se añade al acabarse el tiempo. Cada uno empieza con uno."),
                                   OnlineTimer::LimitText(g_setup.extraSeconds),
                                   [](int by) { g_setup.extraSeconds = OnlineTimer::NextChoice(OnlineTimer::kExtraChoices, g_setup.extraSeconds, by); }),
                FsGameMenu::Amount(Words("More extra time", "Encore du temps", "Más tiempo extra"),
                                   Words("How often a player gets another one, 3 at most.", "Quand un joueur en reçoit un autre, 3 au plus.",
                                         "Cuándo recibe otro un jugador, hasta 3."),
                                   OnlineTimer::EveryText(g_setup.extraEvery),
                                   [](int by) { g_setup.extraEvery = OnlineTimer::NextChoice(OnlineTimer::kEveryChoices, g_setup.extraEvery, by); }),
                FsGameMenu::Amount(Words("Trade offers", "Offres d'échange", "Ofertas"),
                                   Words("How many one player can make to the same player.", "Combien un joueur peut en faire au même joueur.",
                                         "Cuántas puede hacer un jugador al mismo jugador."),
                                   g_setup.tradeOffers == 0 ? Words("no limit", "sans limite", "sin límite") : std::to_string(g_setup.tradeOffers) + Words(" per turn", " par tour", " por turno"),
                                   [](int by) {
                                       g_setup.tradeOffers = by == 0 ? (g_setup.tradeOffers + 1) % (FsTrades::kMost + 1) : std::clamp(g_setup.tradeOffers + by, 0, FsTrades::kMost);
                                   }),
                SaveButton(),
            };
        },
        .parent = &List(),
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

const Screen& ModsTab() {
    static const Screen screen{
        .title = [] { return std::string("Mods"); },
        .buttons = [] {
            const size_t mine = FsMods::Scripts().size(), inside = g_setup.mods.size();
            return std::vector<Button>{
                Choice(Words("Script mods", "Mods", "Mods"),
                       mine == 0 ? Words("You have no script mods to put in.", "Vous n'avez pas de mods à inclure.", "No tienes mods que incluir.")
                                 : Words("Puts in the script mods you have now, or takes them out.", "Ajoute vos mods actuels, ou les retire.",
                                         "Incluye tus mods actuales, o los quita."),
                       {Words("None", "Aucun", "Ninguno"), Words("Included: ", "Inclus : ", "Incluidos: ") + std::to_string(inside != 0 ? inside : mine)},
                       inside == 0 ? 0 : 1, [](int to) {
                           g_setup.mods.clear();
                           if (to == 0) return;
                           for (const auto& script : FsMods::Scripts()) {
                               matchsetup::Mod mod{script.name, script.source};
                               // Line ends of Windows would make the file hard to read.
                               for (size_t at = 0; (at = mod.source.find("\r\n", at)) != std::string::npos;) mod.source.erase(at, 1);
                               g_setup.mods.push_back(std::move(mod));
                           }
                       }),
                SaveButton(),
            };
        },
        .parent = &List(),
        .panel = true,
        .tabs = Tabs,
        .heading = Heading};
    return screen;
}

// ---- the list ----

std::string g_problem, g_problemOf;    // why a preset couldn't be played

void Play(const Setup& setup, const std::string& name) {
    g_problem = FsMatchSetup::Use(setup, FsMatchSetup::From::FreePlay);
    g_problemOf = name;
    if (g_problem.empty()) Leave(kPlayers, true);
}

struct Known {
    std::string name;
    ReadResult read;
};
bool g_readAgain = true;
// Asked in every frame, but the folder is only read when the list opens, after a change, and now and then.
const std::vector<Known>& Presets() {
    using Clock = std::chrono::steady_clock;
    static std::vector<Known> all;
    static Clock::time_point asked, read;
    const Clock::time_point now = Clock::now();
    const bool opened = now - asked > std::chrono::seconds(1);
    asked = now;
    if (!g_readAgain && !opened && now - read < std::chrono::seconds(5)) return all;
    g_readAgain = false;
    read = now;
    all.clear();
    for (const std::string& name : Names()) all.push_back({name, Load(name)});
    return all;
}

FsListPanel::Entry Line(const Known& preset) {
    using FsListPanel::Tone;
    const std::string& name = preset.name;
    FsListPanel::Entry line{.key = name, .name = name};
    const FsListPanel::Action remove{Words("Delete", "Supprimer", "Borrar"), [name] {
                                         std::error_code error;
                                         fs::remove(FileOf(name), error);
                                         g_readAgain = true;
                                     }, Words("Really delete it?", "Vraiment supprimer ?", "¿Borrarlo?")};
    if (!preset.read.setup) {
        line.mark = "!";
        line.texts = {{"", CantUse(preset.read.error), Tone::Bad}};
        line.actions = {remove};
        return line;
    }
    const Setup& setup = *preset.read.setup;
    line.under = FsMatchSetup::BoardName(setup) + ", " + RulesText(setup.rules);
    if (g_problemOf == name && !g_problem.empty()) line.texts.push_back({"", CantUse(g_problem), Tone::Bad});
    const bool files = !FsMods::FileMods().empty();
    if (files)
        line.texts.push_back({"", Words("Your mods that replace files of the game stay on, so your match may differ from the others'.",
                                        "Vos mods qui remplacent des fichiers restent actifs : votre partie peut différer.",
                                        "Tus mods que reemplazan archivos siguen activos y tu partida puede ser distinta."), Tone::Bad});
    line.texts.push_back({"", Words("Target ", "Objectif ", "Objetivo ") + std::to_string(setup.target) + ", " + std::to_string(setup.speed) + "x, " + ModsText(setup.mods.size())});
    line.texts.push_back({Words("Notes", "Notes", "Notas"), Start(setup.notes, 400), Tone::Soft});
    line.actions = {{Words("Play", "Jouer", "Jugar"), [setup, name] { Play(setup, name); }, files ? Words("Play anyway?", "Jouer quand même ?", "¿Jugar así?") : std::string()},
                    {Words("Change", "Modifier", "Cambiar"), [setup, name] {
                         g_setup = setup;
                         g_name = name;
                         Open(Editor());
                     }},
                    remove};
    return line;
}

const FsListPanel::List& Lines() {
    static const FsListPanel::List list{
        .entries = [](int) {
            std::vector<FsListPanel::Entry> lines;
            for (const Known& preset : Presets()) lines.push_back(Line(preset));
            return lines;
        },
        .below = [] {
            return std::vector<FsListPanel::Action>{{Words("Make a preset", "Créer un réglage", "Crear un ajuste"), [] {
                                                         g_setup = FsMatchSetup::Fresh(Rules::Standard, 0);
                                                         g_name.clear();
                                                         Open(Editor());
                                                     }}};
        },
        .help = [] { return Words("Fixes the board, target, speed and mods for a tournament.", "Fixe le plateau, l'objectif, la vitesse et les mods.", "Fija el tablero, el objetivo, la velocidad y los mods."); },
        .empty = [](int) {
            return Words("You have no presets yet. Make one, or put the file that an organiser sent you in the \"tournaments\" folder.",
                         "Aucun réglage pour l'instant. Créez-en un, ou mettez le fichier d'un organisateur dans le dossier « tournaments ».",
                         "Aún no tienes ajustes. Crea uno, o pon el archivo de un organizador en la carpeta \"tournaments\".");
        }};
    return list;
}

void ShowPreset(const std::string& name) {
    g_readAgain = true;
    FsListPanel::SelectNext(Lines(), name);
    Open(List());
}
} // namespace

const Screen& List() {
    static const Screen screen =
        FsListPanel::MakeScreen(Lines(), {.title = [] { return Words("Tournament", "Tournoi", "Torneo"); }, .parent = &FsOwnScreens::OwnMenu()});
    return screen;
}
} // namespace FsTournament
