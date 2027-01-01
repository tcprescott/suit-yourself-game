// Connects the game's rules to mods. Each native here lets the game's own function run first and then asks the
// mods about its answer, so a mod that fails leaves the game's answer in place.
//
// Registering a native is also what keeps the function replaceable: the translator then never copies the
// function into its callers or calls it directly. So a new event needs a wrapper here and nothing else.
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <toml.hpp>

#include "abi_bridge.h"
#include "fs_audience.h"
#include "fs_builtin_mods.h"
#include "fs_event_squares.h"
#include "fs_match_log.h"
#include "fs_mod_buildings.h"
#include "fs_mod_cards.h"
#include "fs_mod_events.h"
#include "fs_mod_looks.h"
#include "fs_mod_memory.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "fs_online_match.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "mod_editor.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "scripting/host.h"

using namespace FsMods;

namespace {
constexpr int32_t kCards = 128;             // venture cards are numbered from 1
constexpr uint32_t kTurnCount = kBoard + 0x53FCu, kTarget = kBoard + 0x540Cu, kDistrictsInUse = kBoard + 0x5420u;
constexpr uint32_t kPosition = 0x40Cu;      // in a player: the square they are on

constexpr int kTurnCards = 4;               // cards mods may play in one turn, so that every turn ends

// Steps of a turn: the numbers Game::GameProgress keeps in kStep.
constexpr uint32_t kStep = 0x38u;
constexpr uint32_t kTurnPlayer = 0x408u;
constexpr uint32_t kStepTurnStart = 0x03u;
constexpr uint32_t kStepStop = 0x09u;       // the player stops on a square
constexpr uint32_t kStepCard = 0x1Fu;       // plays a venture card
constexpr uint32_t kStepTurnEnd = 0x7Eu;    // the square is done, and the turn ends after this

// What scripts call each type of square.
const char* SquareTypeName(uint8_t type) {
    switch (type) {
    case 0x00: return "shop";
    case 0x01: return "bank";
    case 0x02: return "venture";
    case 0x03: case 0x04: case 0x05: case 0x06: return "suit";
    case 0x07: case 0x08: case 0x09: case 0x0A: return "change_of_suit";
    case 0x0B: return "take_a_break";
    case 0x0C: return "boon";
    case 0x0D: return "boom";
    case 0x0E: return "stockbroker";
    case 0x10: return "roll_on";
    case 0x11: return "arcade";
    case 0x12: return "switch";
    case 0x13: return "cannon";
    case 0x2E: return "event";
    default: break;
    }
    if (type >= 0x30 && type <= 0x37) return "vacant_plot";  // 0x30 is empty, the others are built on
    return "other";
}

class Match : public scripting::GameView {
public:
    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (player < 0 || player >= static_cast<int>(kPlayerCount)) return false;
        const uint32_t at = kPlayers + static_cast<uint32_t>(player) * kPlayerSize;
        const auto number = [at](uint32_t offset) { return static_cast<double>(static_cast<int32_t>(Memory::Read32(at + offset))); };
        if (name == "index") *out = player + 1.0;
        else if (name == "level") *out = number(0x400) + 1;
        else if (name == "cash") *out = number(0x408);
        else if (name == "shop_value") *out = number(0x4B8);
        else if (name == "net_worth") *out = number(0x4B0);
        else if (name == "turns") *out = number(0x404);
        else if (name == "suits") {
            // The four suits, and then how many Suit Yourself cards.
            int suits = 0;
            for (uint32_t i = 0; i < 5; ++i) suits += static_cast<int8_t>(Memory::Read8(at + 0x444u + i));
            *out = static_cast<double>(suits);
        } else if (name == "playing") *out = StillPlaying(player);
        else if (name == "rank") {
            // 1 is in the lead. Two who are level have the same rank.
            int rank = 1;
            for (int other = 0; other < static_cast<int>(kPlayerCount); ++other)
                if (other != player && StillPlaying(other) && NetWorth(other) > NetWorth(player)) ++rank;
            *out = static_cast<double>(rank);
        } else if (name == "square") {
            const auto square = static_cast<int32_t>(Memory::Read32(at + kPosition));
            *out = std::monostate();
            if (square >= 0 && square < static_cast<int>(Squares())) *out = scripting::Square{square};
        } else if (name == "stock") {
            std::vector<double> stock;      // by district
            for (uint32_t i = 0; i < Districts(); ++i)
                stock.push_back(static_cast<int32_t>(Memory::Read32(DistrictAddress(static_cast<int>(i)) + 0x14u + static_cast<uint32_t>(player) * 4)));
            *out = std::move(stock);
        } else return false;
        return true;
    }

    bool squareField(int square, const std::string& name, scripting::Field* out) override {
        if (square < 0 || square >= static_cast<int>(Memory::Read32(kSquareCount))) return false;
        const uint32_t at = kBoard + static_cast<uint32_t>(square) * kSquareSize;
        const uint8_t type = Memory::Read8(at + 0x4Du);
        const bool property = type == 0x00 || (type >= 0x30 && type <= 0x37);
        const auto number = [at](uint32_t offset) { return static_cast<double>(static_cast<int32_t>(Memory::Read32(at + offset))); };
        *out = std::monostate();
        if (name == "index") *out = static_cast<double>(square);    // as board editors count them
        else if (name == "type") *out = std::string(SquareTypeName(type));
        else if (name == "owner") {
            const auto owner = static_cast<int32_t>(Memory::Read32(at + 0x20u));
            if (property && owner >= 0 && owner < static_cast<int32_t>(kPlayerCount)) *out = owner + 1.0;
        } else if (name == "district") {
            if (property) *out = static_cast<int8_t>(Memory::Read8(at + 0x18u)) + 1.0;
        } else if (name == "value") {
            if (property) *out = number(0x2Cu);
        } else if (name == "price") {
            if (property) *out = number(0x40u);
        } else if (name == "building") {
            if (const char* building = FsModBuildings::Name(type)) *out = std::string(building);
        } else return false;
        return true;
    }

    bool playing() override { return FsModMemory::Playing(); }

    bool matchField(const std::string& name, scripting::Field* out) override {
        if (name == "players") {
            std::vector<scripting::Player> players;
            for (int i = 0; i < static_cast<int>(kPlayerCount); ++i)
                if (StillPlaying(i)) players.push_back({i});
            *out = std::move(players);
        } else if (name == "squares") {
            std::vector<scripting::Square> squares;
            for (int i = 0; i < static_cast<int>(Squares()); ++i) squares.push_back({i});
            *out = std::move(squares);
        } else if (name == "stock_prices") {
            std::vector<double> prices;     // by district
            for (uint32_t i = 0; i < Districts(); ++i) prices.push_back(static_cast<int32_t>(Memory::Read32(DistrictAddress(static_cast<int>(i)) + 0x68u)));
            *out = std::move(prices);
        } else if (name == "current_player") {
            const uint32_t player = Memory::Read32(kCurrentPlayer);
            *out = std::monostate();
            if (player < kPlayerCount) *out = scripting::Player{static_cast<int>(player)};
        } else if (name == "turn") *out = Memory::Read32(kTurnCount) + 1.0;
        else if (name == "target") *out = static_cast<double>(static_cast<int32_t>(Memory::Read32(kTarget)));
        else if (name == "rules") *out = std::string(Memory::Read32(kEasyRules) != 0 ? "easy" : "standard");
        else return false;
        return true;
    }

    std::optional<std::uint64_t> chance(const scripting::Arguments&) override {
        return FsModMemory::InMatch() ? std::optional(FsModMemory::Chance()) : std::nullopt;
    }
    std::optional<std::int32_t> recall(std::uint32_t key) override { return FsModMemory::Recall(key); }
    bool remember(std::uint32_t key, std::optional<std::int32_t> value) override { return !FsAudience::Reserved(key) && FsModMemory::Remember(key, value); }
    bool ask(const scripting::Question& question) override { return FsAudience::Ask(question); }
    bool giveCard(int player, int card) override { return FsAudience::GiveCard(player, card); }
    bool addCash(int player, std::int32_t amount) override {
        FsModCards::AddCash(player, amount);
        return true;
    }

private:
    static bool StillPlaying(int player) {
        const uint32_t at = PlayerAddress(player);
        return Memory::Read8(at + 0x470u) != 0 && static_cast<int32_t>(Memory::Read32(at + 0x464u)) <= 0;
    }
    static int32_t NetWorth(int player) { return static_cast<int32_t>(Memory::Read32(PlayerAddress(player) + 0x4B0u)); }
    static uint32_t Squares() { return std::min(Memory::Read32(kSquareCount), 128u); }
    static uint32_t Districts() { return std::min(Memory::Read32(kDistrictsInUse), kDistrictCount); }
};

Match g_match;
std::unique_ptr<scripting::Host> g_host;    // only while there are mods
std::vector<std::filesystem::path> g_fileFolders;
std::vector<std::string> g_fileMods;        // the names of the mods they belong to
std::map<std::string, std::string> g_hashes;    // of the mods that loaded, by name
std::size_t g_logged = 0;
std::vector<Script> g_scripts;              // the player's own
struct Running {                            // what belongs to a host
    std::unique_ptr<scripting::Host> host;
    std::map<std::string, std::string> hashes;
    std::size_t logged = 0;
};
Running g_other;                            // of a match with its own scripts: those, or the player's meanwhile
bool g_swapped = false;
std::vector<scripting::Change> g_salaryChanges;     // what mods changed about the last salary worked out
bool g_stopped = false;                     // a player stopped and the mods have not been asked about it yet
int g_turnCards = 0;                        // cards that mods played in this turn

// What is in the mods folder, by name, so that every PC loads the mods in the same order.
struct ModOnDisk {
    std::filesystem::path script;           // empty if it has none
    std::filesystem::file_time_type changed;
    std::uintmax_t size = 0;
    bool files = false;                     // it replaces files of the disc
    const BuiltInMod* builtIn = nullptr;    // it comes with Suit Yourself, and has no file
    bool operator==(const ModOnDisk&) const = default;
};
using ModsOnDisk = std::map<std::string, ModOnDisk>;
std::map<std::string, ModOnDisk> g_turnedOff;    // there too, but not to be used
struct Choices {                            // what the player chose in the list
    std::set<std::string> off;              // mods in the folder: they are on otherwise
    std::set<std::string> on;               // built-in mods: they are off otherwise
};
std::optional<Choices> g_choices;           // once read
ModsOnDisk g_onDisk;                        // when the mods were last loaded
ModsOnDisk g_seenOnDisk;                    // a moment ago
std::map<std::string, std::string> g_problems;  // why the script that a mod has now can't run
bool g_loaded = false;
bool g_startOver = false;                   // the texts and board defaults have to be asked for again

std::string Utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

// FNV-1a. Tells two versions of a mod apart in the match log.
std::string Hash(const std::string& text) {
    uint64_t hash = 0xCBF29CE484222325u;
    for (const char c : text) hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001B3u;
    std::string out;
    for (int shift = 60; shift >= 0; shift -= 4) out += "0123456789abcdef"[hash >> shift & 15];
    return out;
}

void WriteFloat(uint32_t address, float value) { Memory::Write32(address, std::bit_cast<uint32_t>(value)); }

// A screen's layout (Scene::Layout::Obj) and the texts in it. Runs game functions, so the caller must put the
// registers back.
class Layout {
public:
    Layout(CpuContext* ctx, uint32_t layout) : ctx_(ctx), layout_(layout), scratch_((ctx->gpr[1] - kScratch) & ~31u) {
        Memory::Write32(scratch_ - 32, ctx->gpr[1]);
        ctx->gpr[1] = scratch_ - 32;
    }

    // The pane with this name, or 0.
    uint32_t pane(const char* name) {
        static const auto find = ::GuestFunctions::NextTranslation(0x8006EB44u);
        ctx_->gpr[3] = layout_;
        ctx_->gpr[4] = put(scratch_, name);
        (*find)(ctx_);
        return ctx_->gpr[3];
    }

    // Text in UTF-8. The game makes room for longer texts itself.
    void setText(const char* name, const std::string& text) {
        static const auto set = ::GuestFunctions::NextTranslation(0x800708B0u);
        ctx_->gpr[3] = layout_;
        ctx_->gpr[4] = put(scratch_, name);
        ctx_->gpr[5] = put(scratch_ + 32, text);
        ctx_->gpr[6] = 1;
        (*set)(ctx_);
    }

private:
    static constexpr uint32_t kScratch = 0x400;

    static uint32_t put(uint32_t address, const std::string& text) {
        const uint32_t size = std::min<uint32_t>(static_cast<uint32_t>(text.size()), kScratch - 64);
        for (uint32_t i = 0; i < size; ++i) Memory::Write8(address + i, static_cast<uint8_t>(text[i]));
        Memory::Write8(address + size, 0);
        return address;
    }

    CpuContext* ctx_;
    uint32_t layout_;
    uint32_t scratch_;
};

std::function<void(const std::string&, const std::string&)> g_print; // gets what mods print

std::unique_ptr<scripting::Host> NewHost() {
    std::vector<std::string> events;
    for (const ModEvent& event : kModEvents) events.emplace_back(event.name);
    auto host = std::make_unique<scripting::Host>(g_match, std::move(events));
    host->letRemember({kModMemoryEvents.begin(), kModMemoryEvents.end()});
    host->onPrint([](const std::string& name, const std::string& line) { if (g_print) g_print(name, line); });
    return host;
}

// The first line of a text box, in UTF-8.
std::string FirstLine(uint32_t box) {
    const uint32_t text = Memory::Read32(box + 0xD8u);
    const uint32_t length = Memory::Read16(box + 0xFEu);
    std::string out;
    for (uint32_t i = 0; text != 0 && i < length; ++i) {
        const uint32_t c = Memory::Read16(text + i * 2);
        if (c == 0 || c == '\n') break;
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3F));
        else ((out += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

} // namespace

namespace FsMods {
scripting::Host* RunningMods() { return g_host.get(); }
bool AnyScripts() { return g_host != nullptr; }
scripting::Host* Listeners(const char* event) { return g_host && g_host->handles(event) ? g_host.get() : nullptr; }

void WriteLog() {
    if (!g_host) return;
    for (; g_logged < g_host->log().size(); ++g_logged)
        RT_LOG(RT_TAG_RUNTIME) << "Mod " << g_host->log()[g_logged] << std::endl;
}
int PlayerAt(uint32_t address) {
    const uint32_t offset = address - kPlayers;
    return offset % kPlayerSize == 0 && offset / kPlayerSize < kPlayerCount ? static_cast<int>(offset / kPlayerSize) : -1;
}

int SquareAt(uint32_t address) {
    const uint32_t offset = address - kBoard;
    return offset % kSquareSize == 0 && offset / kSquareSize < Memory::Read32(kSquareCount) ? static_cast<int>(offset / kSquareSize) : -1;
}

int DistrictAt(uint32_t address) {
    const uint32_t offset = address - kDistricts;
    return offset % kDistrictSize == 0 && offset / kDistrictSize < kDistrictCount ? static_cast<int>(offset / kDistrictSize) : -1;
}

const std::vector<std::string>& CharacterNames() {
    static const std::vector<std::string> names = {
        "mario", "luigi", "peach", "yoshi", "bowser", "toad", "donkey_kong", "wario", "waluigi", "daisy", "birdo",
        "diddy_kong", "bowser_jr", "slime", "princessa", "kiryl", "yangus", "angelo", "platypunk", "bianca", "alena",
        "carver", "jessica", "dragonlord", "stella", "patty", "goodybag", "healslime", "lakitu"};
    return names;
}

const std::string& CharacterName(int character) {
    static const std::string none;
    return character >= 0 && character < kCharacterCount ? CharacterNames()[static_cast<std::size_t>(character)] : none;
}

int CharacterNumber(const std::string& name) {
    const auto& names = CharacterNames();
    const auto found = std::find(names.begin(), names.end(), name);
    return found == names.end() ? -1 : static_cast<int>(found - names.begin());
}

const std::vector<Script>& Scripts() { return g_scripts; }
const std::vector<std::string>& FileMods() { return g_fileMods; }

std::string Prepare(const std::vector<Script>& scripts) {
    PutBack();
    g_other = {};
    if (scripts.empty()) return {};
    g_other.host = NewHost();
    for (const Script& script : scripts) {
        if (!g_other.host->load(script.name, script.source)) {
            const std::string why = g_other.host->log().empty() ? script.name : g_other.host->log().back();
            g_other = {};
            return why;
        }
        g_other.hashes[script.name] = Hash(script.source);
    }
    return {};
}

static void Swap() {
    std::swap(g_host, g_other.host);
    std::swap(g_hashes, g_other.hashes);
    std::swap(g_logged, g_other.logged);
    g_salaryChanges.clear();
    g_stopped = false;
    g_turnCards = 0;
    g_swapped = !g_swapped;
    // The words and colors belong to the mods too.
    FsModLooks::ChangeColors();
    g_startOver = true;
}
void SwapIn() { if (!g_swapped) Swap(); }
void PutBack() {
    if (!g_swapped) return;
    WriteLog();
    Swap();
    g_other = {};
}

const std::vector<std::filesystem::path>& FileFolders() { return g_fileFolders; }

std::filesystem::path ModsFolder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "mods"; }

static Choices& Chosen() {
    if (g_choices) return *g_choices;
    g_choices.emplace();
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        for (const auto& name : toml::find_or(file, "mods", "off", std::vector<std::string>())) g_choices->off.insert(name);
        for (const auto& name : toml::find_or(file, "mods", "built_in", std::vector<std::string>())) g_choices->on.insert(name);
    } catch (const std::exception&) {
        // No settings yet, or not readable: the player chose nothing.
    }
    return *g_choices;
}

void Turn(const std::string& name, bool on) {
    const auto one = g_onDisk.contains(name) ? g_onDisk.at(name) : g_turnedOff.contains(name) ? g_turnedOff.at(name) : ModOnDisk();
    const bool builtIn = one.builtIn != nullptr;
    std::set<std::string>& chosen = builtIn ? Chosen().on : Chosen().off;
    if (on == builtIn ? !chosen.insert(name).second : chosen.erase(name) == 0) return;
    toml::array names;
    for (const std::string& each : chosen) names.emplace_back(each);
    toml::value list(std::move(names));
    list.as_array_fmt().fmt = toml::array_format::oneline;
    RuntimeConfigFile::WriteSetting("mods", builtIn ? "built_in" : "off", toml::format(list));
    Reload();
}

// A mod is a script, or a folder with a "mod.luau", a "files" folder, or both. Nothing if the folder can't be read.
static std::optional<ModsOnDisk> LookOnDisk() {
    ModsOnDisk mods, off;
    std::error_code error, ignored;
    for (std::filesystem::directory_iterator it(ModsFolder(), error), end; !error && it != end; it.increment(error)) {
        const auto& path = it->path();
        ModOnDisk mod;
        if (it->is_directory(ignored)) {
            mod.files = std::filesystem::is_directory(path / "files", ignored);
            if (std::filesystem::exists(path / "mod.luau", ignored)) mod.script = path / "mod.luau";
        } else if (path.extension() == ".luau") {
            mod.script = path;
        } else {
            continue;
        }
        if (!mod.script.empty()) {
            mod.changed = std::filesystem::last_write_time(mod.script, ignored);
            mod.size = std::filesystem::file_size(mod.script, ignored);
        }
        const std::string name = Utf8(path.filename());
        (Chosen().off.contains(name) ? off : mods)[name] = mod;
    }
    if (error) return std::nullopt;
    for (const BuiltInMod& mod : BuiltInMods()) {
        if (mods.contains(mod.name) || off.contains(mod.name)) continue;    // the player's own mod of that name
        (Chosen().on.contains(mod.name) ? mods : off)[mod.name].builtIn = &mod;
    }
    g_turnedOff = std::move(off);
    return mods;
}

// Loads what is new or changed, and drops what is gone. A mod whose new version is refused keeps running the old one.
void Reload() {
    if (OnlineMatch::Playing()) return;    // the others have the scripts as they were; Watch does it afterwards
    const auto found = LookOnDisk();
    if (!found) return;
    // During a match with scripts of its own, the player's are set aside.
    auto& host = g_swapped ? g_other.host : g_host;
    auto& hashes = g_swapped ? g_other.hashes : g_hashes;
    if (!host && !found->empty()) host = NewHost();
    bool changed = false;
    for (const auto& [name, before] : g_onDisk) {
        const auto now = found->find(name);
        if (now != found->end() && (!now->second.script.empty() || now->second.builtIn)) continue;
        g_problems.erase(name);
        if (hashes.erase(name) == 0) continue;
        host->remove(name);
        std::erase_if(g_scripts, [&](const Script& script) { return script.name == name; });
        RT_LOG(RT_TAG_RUNTIME) << "Mod " << name << ": removed" << std::endl;
        changed = true;
    }
    for (const auto& [name, mod] : *found) {
        if (const auto before = g_onDisk.find(name); before != g_onDisk.end() && before->second == mod) continue;
        g_problems.erase(name);
        if (mod.script.empty() && !mod.builtIn) {
            if (mod.files) continue;
            g_problems[name] = "has neither mod.luau nor a files folder";
        } else {
            std::ifstream file;
            if (!mod.builtIn) file.open(mod.script, std::ios::binary);
            const std::string source = mod.builtIn ? mod.builtIn->source : std::string(std::istreambuf_iterator<char>(file), {});
            if (!mod.builtIn && (!file.is_open() || file.bad())) {
                g_problems[name] = "could not be read";
            } else if (!host->load(name, source)) {
                g_problems[name] = host->log().back().substr(name.size() + std::string(": refused: ").size());
                continue;   // the host's log says so
            } else {
                hashes[name] = Hash(source);
                const auto script = std::find_if(g_scripts.begin(), g_scripts.end(), [&](const Script& other) { return other.name == name; });
                if (script != g_scripts.end()) script->source = source;
                else g_scripts.push_back({name, source});
                RT_LOG(RT_TAG_RUNTIME) << "Mod " << name << ": loaded" << std::endl;
                changed = true;
                continue;
            }
        }
        RT_LOG(RT_TAG_RUNTIME) << "Mod " << name << ": " << g_problems[name] << std::endl;
    }
    g_onDisk = g_seenOnDisk = *found;
    WriteLog();
    if (!changed) return;
    host->sort();
    std::sort(g_scripts.begin(), g_scripts.end(), [](const Script& a, const Script& b) { return a.name < b.name; });
    if (!g_loaded) return;
    g_startOver = true;
    if (!g_swapped) {
        g_salaryChanges.clear();
        MatchLog::Event("mods_changed", {});
    }
}

void Load() {
    std::error_code ignored;
    std::filesystem::create_directories(ModsFolder(), ignored);
    Reload();
    // The game learns about these files when it starts, and never again.
    for (const auto& [name, mod] : g_onDisk) {
        if (!mod.files) continue;
        g_fileFolders.push_back(ModsFolder() / RuntimeConfigFile::PathFromUtf8(name) / "files");
        g_fileMods.push_back(name);
        RT_LOG(RT_TAG_RUNTIME) << "Mod " << name << ": replaces files" << std::endl;
    }
    g_loaded = true;
}

void Watch() {
    if (!g_loaded) return;
    using Clock = std::chrono::steady_clock;
    static Clock::time_point next;
    if (const auto now = Clock::now(); now >= next) {
        next = now + std::chrono::milliseconds(300);
        // Only once a file has stayed the same for a moment, because it may still be being written.
        if (auto found = LookOnDisk()) {
            if (*found != g_onDisk && *found == g_seenOnDisk) Reload();
            g_seenOnDisk = std::move(*found);
        }
    }
    if (g_startOver) {
        g_startOver = false;
        AskAgain();
    }
}

std::vector<Mod> Loaded() {
    std::vector<Mod> all;
    if (!g_host) return all;
    for (const auto& mod : g_host->mods()) all.push_back({mod.name, g_hashes[mod.name], mod.active});
    return all;
}

std::vector<Listed> List() {
    std::vector<Listed> all;
    const auto& host = g_swapped ? g_other.host : g_host;
    const auto running = host ? host->mods() : std::vector<scripting::Host::Status>();
    for (const auto& [name, mod] : g_onDisk) {
        Listed listed{name, mod.script, Listed::State::None, {}, false};
        for (const auto& status : running) {
            if (status.name != name) continue;
            listed.state = status.active ? Listed::State::On : Listed::State::Off;
            listed.problem = status.problem;
        }
        if (const auto problem = g_problems.find(name); problem != g_problems.end()) listed.problem = problem->second;
        listed.restart = mod.files != (std::find(g_fileMods.begin(), g_fileMods.end(), name) != g_fileMods.end());
        listed.files = mod.files;
        listed.builtIn = mod.builtIn;
        all.push_back(std::move(listed));
    }
    for (const auto& [name, mod] : g_turnedOff) {
        const bool stillReplaces = std::find(g_fileMods.begin(), g_fileMods.end(), name) != g_fileMods.end();
        all.push_back({name, mod.script, Listed::State::None, {}, mod.files, stillReplaces, true, mod.builtIn});
    }
    std::sort(all.begin(), all.end(), [](const Listed& a, const Listed& b) {
        return a.builtIn && b.builtIn ? a.builtIn < b.builtIn : !a.builtIn != !b.builtIn ? !a.builtIn : a.name < b.name;
    });
    return all;
}

void OnPrint(std::function<void(const std::string&, const std::string&)> print) { g_print = std::move(print); }

void DrawSettings() {
    const auto mods = List();
    if (mods.empty() || mods.front().builtIn) ImGui::TextUnformatted("You have no mods of your own.");
    const BuiltInMod* before = nullptr;
    for (const auto& mod : mods) {
        // The same groups as in the game's own menu (fs_mods_menu.cpp).
        if (mod.builtIn && (before == nullptr || before->group != mod.builtIn->group))
            ImGui::SeparatorText(mod.builtIn->group == ModGroup::Rules ? "Built in: rules" : mod.builtIn->group == ModGroup::Computers ? "Built in: computers" : "Built in: looks");
        before = mod.builtIn;
        const char* state = mod.chosenOff ? "off" : mod.state == Listed::State::On ? "on" : mod.state == Listed::State::Off ? "switched off" : mod.files ? "replaces files" : "not loaded";
        bool on = !mod.chosenOff;
        ImGui::PushID(mod.name.c_str());
        if (ImGui::Checkbox("##on", &on)) Turn(mod.name, on);
        ImGui::PopID();
        ImGui::SameLine();
        ImGui::Text("%s: %s", mod.name.c_str(), state);
        if (mod.builtIn && ImGui::IsItemHovered()) ImGui::SetTooltip("Original: %s\nWith this mod: %s", mod.builtIn->original.english, mod.builtIn->changed.english);
        if (!mod.script.empty()) {
            ImGui::SameLine();
            ImGui::PushID(mod.name.c_str());
            if (ImGui::Button("Edit")) ModEditor::Open(mod.name);
            ImGui::PopID();
        }
        if (!mod.problem.empty()) {
            ImGui::Indent();
            if (mod.state == Listed::State::On) ImGui::TextUnformatted("The last good version is running, because the new one can't:");
            ImGui::TextUnformatted(mod.problem.c_str());
            ImGui::Unindent();
        }
        if (mod.restart) {
            ImGui::Indent();
            ImGui::TextUnformatted("Restart the game for the files it replaces.");
            ImGui::Unindent();
        }
    }
    if (g_swapped) ImGui::TextUnformatted("This match has mods of its own, so yours wait until it ends.");
    ImGui::Separator();
    static const std::string folder = Utf8(ModsFolder());
    ImGui::TextUnformatted("Put mods in this folder. Changes to scripts count at once, also during a match, but only after an online match.");
    ImGui::TextUnformatted(folder.c_str());
    if (ImGui::Button("Open the mod editor")) ModEditor::Open();
}

int Land(int player, int square, int card) {
    g_stopped = false;
    auto* host = Listeners("land");
    if (!host || g_turnCards >= kTurnCards) return card;
    int chosen = host->numberAt("land", player, square, card, 0, kCards);
    if (chosen != card && !FsModCards::Works(chosen)) chosen = card;
    WriteLog();
    if (chosen != card) {
        const MatchLog::Step step("land_card", {{"player", player}, {"square", square}, {"card", chosen}});
        MatchLog::ModChanged("land", player, card, chosen);
    }
    if (chosen != 0 && chosen != card) ++g_turnCards;
    return chosen;
}

// Buying, paying and promotions all lead to the last step of a turn, and exec moves to its next step only when it
// returns. So its start is the one place that sees every turn end before it happens. A card leads there as well,
// but then nobody stopped since.
void BeforeStep(CpuContext* ctx) {
    if (!g_host) return;
    const uint32_t progress = ctx->gpr[3];
    FsAudience::BeforeStep(ctx);
    const uint32_t step = Memory::Read32(progress + kStep);
    if (step == kStepTurnStart) g_turnCards = 0;
    if (step == kStepStop) g_stopped = true;
    if (step != kStepTurnEnd || !g_stopped) return;
    const uint32_t player = Memory::Read32(progress + kTurnPlayer);
    if (player >= kPlayerCount) return;
    const int square = static_cast<int32_t>(Memory::Read32(kPlayers + player * kPlayerSize + kPosition));
    int card = Land(static_cast<int>(player), square, 0);
    if (card == 0 && g_turnCards < kTurnCards && (card = FsAudience::TakeCard(static_cast<int>(player))) != 0) {
        ++g_turnCards;
        MatchLog::Event("given_card", {{"player", static_cast<int>(player)}, {"card", card}});
    }
    if (card == 0) return;
    FsEventSquares::PlayCard(static_cast<uint32_t>(card));
    const CpuContext saved = *ctx;
    ctx->gpr[4] = kStepCard;
    ctx->gpr[5] = ctx->gpr[6] = 0xFFFFFFFFu;    // no steps to go to afterwards
    ctx->gpr[7] = 0;
    static const auto changeMode = ::GuestFunctions::NextTranslation(0x800C08E8u);
    (*changeMode)(ctx);
    *ctx = saved;
}
} // namespace FsMods

// Gm::Player::IsSalary() const: do the player's suits earn a salary at the bank?
extern "C" void FS_IsSalary(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800914A8u);
    const int player = g_host ? PlayerAt(ctx->gpr[3]) : -1;
    (*next)(ctx);
    if (player < 0) return;
    const bool allowed = ctx->gpr[3] != 0;
    ctx->gpr[3] = g_host->flag("can_collect_salary", player, allowed);
    MatchLog::ModChanged("can_collect_salary", player, allowed, ctx->gpr[3] != 0);
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00914A8, FS_IsSalary, "FS_IsSalary");

// Gm::Player::CalcSalary() const: what the salary is worth. The bank, the salary screen, some venture cards and
// the computer players' planning all ask this.
extern "C" void FS_CalcSalary(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800914F8u);
    const int player = g_host ? PlayerAt(ctx->gpr[3]) : -1;
    (*next)(ctx);
    if (player < 0) return;
    const int32_t amount = static_cast<int32_t>(ctx->gpr[3]);
    g_salaryChanges.clear();
    ctx->gpr[3] = static_cast<uint32_t>(g_host->number("salary", player, amount, 0, kMostCash, &g_salaryChanges));
    MatchLog::ModChanged("salary", player, amount, static_cast<int32_t>(ctx->gpr[3]));
    WriteLog();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00914F8, FS_CalcSalary, "FS_CalcSalary");

// Game::PlayerLevelUpUI::SyncData(): fills in the pay screen. Basic salary, promotion bonus and shop bonus are lines
// of their own, and what mods changed goes below them, so that the lines add up to the total. The screen has no
// spare lines, so the last one holds several, and all of them move closer together.
extern "C" void FS_SyncPayScreen(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80118D70u);
    const uint32_t layout = Memory::Read32(ctx->gpr[3] + 0x30u);
    g_salaryChanges.clear();
    (*next)(ctx);
    if (!g_host || layout == 0) return;
    std::vector<scripting::Change> lines = g_salaryChanges;
    if (lines.size() > 2) {
        for (std::size_t i = 2; i < lines.size(); ++i) lines[1].amount += lines[i].amount;
        lines[1].label = "Other mods";
        lines.resize(2);
    }

    struct Style { float top, pitch, scale; };
    static constexpr std::array<Style, 3> kStyles{{{51.0f, 26.0f, 1.0f}, {54.0f, 20.0f, 0.88f}, {56.0f, 15.5f, 0.7f}}};
    const Style style = kStyles[lines.size()];
    const auto extra = static_cast<float>(lines.size());
    const CpuContext saved = *ctx;
    Layout screen(ctx, layout);
    struct Column { std::array<const char*, 3> panes; float width, height; };
    static constexpr std::array<Column, 2> kColumns{{{{"t_mes01_b", "t_mes02_b", "t_mes03_b"}, 18.0f, 22.11f},
                                                     {{"t_money01", "t_money02", "t_money03"}, 20.0f, 25.41f}}};
    for (const Column& column : kColumns) {
        for (std::size_t row = 0; row < column.panes.size(); ++row) {
            const uint32_t box = screen.pane(column.panes[row]);
            if (box == 0) continue;
            const float rows = row == 2 ? extra : 0.0f;     // more lines in this box, which stays centred on them
            WriteFloat(box + 0x30u, style.top - style.pitch * (static_cast<float>(row) + rows / 2));
            WriteFloat(box + 0xE8u, column.width * style.scale);
            WriteFloat(box + 0xECu, column.height * style.scale);
            WriteFloat(box + 0xF0u, style.pitch - column.height * style.scale);
        }
    }
    if (!lines.empty()) {
        const uint32_t labels = screen.pane("t_mes03_b");
        const uint32_t amounts = screen.pane("t_money03");
        if (labels != 0 && amounts != 0) {
            std::string label = FirstLine(labels);
            std::string amount = FirstLine(amounts);
            const std::string unit = amount.substr(std::min(amount.size(), amount.find_last_of("0123456789") + 1));
            for (const auto& line : lines) {
                label += "\n" + line.label;
                amount += "\n" + std::to_string(line.amount) + unit;
            }
            screen.setText("t_mes03_b", label);
            screen.setText("t_money03", amount);
        }
    }
    *ctx = saved;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0118D70, FS_SyncPayScreen, "FS_SyncPayScreen");
