// Mods: scripts from the "mods" folder beside Config.toml. See libs/scripting for the sandbox they run in.
// Everything here runs on the game thread.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct CpuContext;

namespace FsMods {
struct BuiltInMod;

// Loads every mod. Call once, before the game starts.
void Load();
// Loads the scripts in the folder that changed since, so that the running game uses them. Call it between frames.
void Reload();
// Call each frame: does that by itself soon after a file has changed.
void Watch();
std::filesystem::path ModsFolder();
// Every mod in the folder, and then those that come with Suit Yourself.
struct Listed {
    std::string name;
    std::filesystem::path script;   // empty if it has none
    enum class State { None, On, Off } state;   // of its script; Off after a failure
    std::string problem;            // of the version in the folder; an older one can be On all the same
    bool files;                     // it replaces files of the disc
    bool restart = false;           // and that changed since the game started
    bool chosenOff = false;         // the player turned it off, or never turned a built-in one on
    const BuiltInMod* builtIn = nullptr;
};
std::vector<Listed> List();
// Turns a mod on or off. It stays in the folder.
void Turn(const std::string& name, bool on);
// Who gets what mods print, one line at a time. It must not call the functions here.
void OnPrint(std::function<void(const std::string& name, const std::string& line)> print);
// Every mod that loaded, with a hash of its file.
struct Mod {
    std::string name, hash;
    bool active;
};
std::vector<Mod> Loaded();
// The scripts among them.
struct Script {
    std::string name, source;
};
const std::vector<Script>& Scripts();
// Other scripts for one match. Prepare gets them ready and returns why they can't run, or nothing. SwapIn has them run
// instead of the player's own, and PutBack undoes that.
std::string Prepare(const std::vector<Script>& scripts);
void SwapIn();
void PutBack();
// The mods that replace files of the disc, as the game found them when it started.
const std::vector<std::string>& FileMods();
// The "files" folder of every mod that has one, in load order. They replace files of the disc.
const std::vector<std::filesystem::path>& FileFolders();
// The game has read a language file into this table (Message::MessageData), so mods can change the words.
void TextLoaded(uint32_t table);
// The mod list in the menu bar (F10).
void DrawSettings();

// Asks the mods which venture card to play, 1 to 128, after `player` (0 to 3) stopped on `square`. 0 is none.
// `card` is the card the game would play. Call it when the card is about to be played: it counts as the answer
// for this stop, so the mods are not asked again at the end of the turn.
int Land(int player, int square, int card);
// Asks the mods about a roll of the die, right after Game::GameProgress::RollDice(wanted, kind) gave `number`.
// Returns the number to use.
int Rolled(uint32_t progress, int wanted, int kind, int number);
// Call at the start of a wrapper of Game::GameProgress::exec. May change the step it is about to run. Leaves the
// registers as they were.
void BeforeStep(CpuContext* ctx);

} // namespace FsMods
