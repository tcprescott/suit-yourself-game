// Suit Yourself > Mods: groups on top, the mods with their switches on the left, and what the selected one changes on the
// right. The panel itself is fs_list_panel.cpp.
//
// Names and descriptions of the player's own mods come from files that others may have made. They are only drawn, never
// put in the game's own texts.
#include "fs_mods_menu.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "fs_builtin_mods.h"
#include "fs_list_panel.h"
#include "fs_mod_about.h"
#include "fs_mods.h"
#include "fs_own_screens.h"
#include "mod_editor.h"

namespace FsModsMenu {
using FsGameMenu::Words;
using FsListPanel::Tone;
using FsMods::Listed;
using FsMods::ModGroup;
namespace ModsMenu {    // named, because the runtime's files are compiled together

enum Tab { kAll, kRules, kComputers, kLooks, kYours, kTabs };
std::vector<Listed> g_mods;    // all of them, as of this frame

bool Fits(const Listed& mod, int tab) {
    if (tab == kAll) return true;
    if (!mod.builtIn) return tab == kYours;
    return tab == (mod.builtIn->group == ModGroup::Rules ? kRules : mod.builtIn->group == ModGroup::Computers ? kComputers : kLooks);
}
// The player wants it, but it doesn't run.
bool Fails(const Listed& mod) { return !mod.chosenOff && (mod.state == Listed::State::Off || (!mod.problem.empty() && mod.state != Listed::State::On)); }
std::ptrdiff_t CountRunning(int tab) {
    return std::ranges::count_if(g_mods, [&](const Listed& mod) { return Fits(mod, tab) && !mod.chosenOff && !Fails(mod); });
}

std::string TabText(int tab) {
    switch (tab) {
    case kRules: return Words("Rules", "Règles", "Reglas");
    case kComputers: return Words("Computers", "Ordinateur", "Máquina");
    case kLooks: return Words("Looks", "Aspect", "Aspecto");
    case kYours: return Words("Yours", "Les vôtres", "Tuyos");
    default: return Words("All", "Tous", "Todos");
    }
}
std::string NameOf(const Listed& mod) { return mod.builtIn ? Words(mod.name.c_str(), mod.builtIn->french, mod.builtIn->spanish) : mod.name.ends_with(".luau") ? mod.name.substr(0, mod.name.size() - 5) : mod.name; }
// What the selected mod of the player's says about itself. It is read again now and then, as the player may be writing it.
const std::string& AboutOf(const Listed& mod) {
    static std::filesystem::path of;
    static std::string about;
    static int age = 0;
    if (of == mod.script && ++age < 60) return about;
    of = mod.script;
    age = 0;
    std::string source(2048, '\0');
    std::ifstream file;
    if (!of.empty()) file.open(of, std::ios::binary);
    file.read(source.data(), static_cast<std::streamsize>(source.size()));
    source.resize(static_cast<size_t>(std::max<std::streamsize>(0, file.gcount())));
    about = FsMods::AboutIn(source);
    return about;
}
std::string Origin(const Listed& mod) {
    if (!mod.builtIn) return mod.files ? Words("Added by you, replaces files", "Ajouté par vous, remplace des fichiers", "Añadido por ti, cambia archivos")
                                       : Words("Added by you", "Ajouté par vous", "Añadido por ti");
    for (int tab = kRules; tab < kYours; ++tab)
        if (Fits(mod, tab)) return TabText(tab) + Words(", built in", ", intégré", ", incluido");
    return {};
}
std::string Help() {
    const auto on = CountRunning(kAll);
    if (g_mods.empty()) return " ";    // A button that starts without a help line never gets one.
    if (on == 0) return Words("No mod is on: the game plays as the original.", "Aucun mod actif : le jeu reste l'original.", "Ningún mod activo: el juego es el original.");
    if (on == 1) return Words("1 mod is on.", "1 mod est actif.", "1 mod activo.");
    return std::to_string(on) + Words(" mods are on.", " mods sont actifs.", " mods activos.");
}

std::vector<std::string> Tabs() {
    g_mods = FsMods::List();    // the tabs are asked first in each frame
    std::vector<std::string> tabs;
    for (int tab = 0; tab < kTabs; ++tab) {
        // Only groups with something on say how much, so that it is seen at a glance.
        const auto on = CountRunning(tab);
        tabs.push_back(TabText(tab) + (on == 0 ? "" : " (" + std::to_string(on) + ")"));
    }
    return tabs;
}

FsListPanel::Entry Line(const Listed& mod) {
    FsListPanel::Entry entry{.key = mod.name,
                             .name = NameOf(mod),
                             .state = mod.chosenOff ? FsListPanel::Switch::Off : Fails(mod) ? FsListPanel::Switch::Broken : FsListPanel::Switch::On,
                             .under = Origin(mod),
                             .actions = {{"", [name = mod.name, on = mod.chosenOff] { FsMods::Turn(name, on); }}}};
    if (mod.builtIn) {
        const auto in = [](const FsMods::InWords& words) { return Words(words.english, words.french, words.spanish); };
        entry.texts = {{"Original", in(mod.builtIn->original), Tone::Soft}, {Words("With this mod", "Avec ce mod", "Con este mod"), in(mod.builtIn->changed), Tone::Good}};
    } else {
        // Only the selected one is read from its file.
        const std::string about = mod.name == FsListPanel::Selected() ? AboutOf(mod) : std::string();
        if (!about.empty() || mod.problem.empty())
            entry.texts.push_back({"", about.empty() ? Words("It says nothing about itself.", "Il ne dit rien sur lui-même.", "No dice nada sobre sí mismo.") : about});
    }
    if (!mod.problem.empty())
        entry.texts.push_back({"", (mod.state == Listed::State::On ? Words("The last good version is running: ", "La dernière version valable tourne : ", "Funciona la última versión buena: ") : "") + mod.problem, Tone::Bad});
    else if (mod.restart)
        entry.texts.push_back({"", Words("Start the game again for this to count.", "Redémarrez le jeu pour l'appliquer.", "Reinicia el juego para aplicarlo."), Tone::Bad});
    if (!mod.script.empty()) entry.actions.push_back({Words("Edit this mod", "Modifier ce mod", "Editar este mod"), [name = mod.name] { ModEditor::Open(name); }});
    return entry;
}

std::vector<FsListPanel::Action> Below() {
    std::vector<FsListPanel::Action> below{{Words("Mod editor", "Éditeur de mods", "Editor de mods"), [] { ModEditor::Open({}); }}};
    if (std::ranges::any_of(g_mods, [](const Listed& mod) { return !mod.chosenOff; }))
        below.push_back({Words("Turn all off", "Tout désactiver", "Desactivar todos"), [] {
                             for (const Listed& mod : FsMods::List()) if (!mod.chosenOff) FsMods::Turn(mod.name, false);
                         }, Words("Really turn all off?", "Vraiment tous ?", "¿Seguro?")});
    return below;
}
} // namespace ModsMenu
using namespace ModsMenu;

const FsGameMenu::Screen& Screen() {
    static const FsListPanel::List list{
        .tabs = Tabs,
        .entries = [](int tab) {
            std::vector<FsListPanel::Entry> lines;
            for (const Listed& mod : g_mods) if (Fits(mod, tab)) lines.push_back(Line(mod));
            return lines;
        },
        .below = Below,
        .help = Help,
        .empty = [](int) {
            return Words("You have no mods of your own yet. Write one in the mod editor, or put one in the mods folder.",
                         "Aucun mod à vous pour l'instant. Écrivez-en un dans l'éditeur, ou mettez-en un dans le dossier mods.",
                         "Aún no tienes mods propios. Escribe uno en el editor o ponlo en la carpeta mods.");
        }};
    static const FsGameMenu::Screen screen = FsListPanel::MakeScreen(list, {.title = [] { return std::string("Mods"); }, .parent = &FsOwnScreens::OwnMenu()});
    return screen;
}

} // namespace FsModsMenu
