// Plays a match by a match setup.
//
// The game keeps what was chosen for a match in one block (Game::GAMESELECT_INFO), and makes the match from it. So a
// setup is written there, and the screens that would ask are skipped: from the opponents straight to the start, where
// the list of boards would open. It is written once more when the match is made, because a few screens change parts.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_match_setup.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <system_error>

#include "boardfile/io.h"
#include "custom_boards.h"
#include "fs_chatter.h"
#include "fs_guest.h"
#include "fs_mods.h"
#include "fs_speed.h"
#include "fs_trades.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace fs = std::filesystem;

namespace FsMatchSetup {
namespace {
using matchsetup::Setup;

constexpr uint32_t kVolatile = 0x8081727Cu, kSelection = 0x214u;    // Flag::Volatile's block, and the match in it
constexpr uint32_t kMap = 0x214u, kTarget = 0x218u, kEasy = 0x226u, kNoComputerTrades = 0x227u, kBankruptcies = 0x229u;
constexpr uint32_t kOnlyBlocks = 0x22Au, kOrderAsPicked = 0x22Bu, kVacantPlots = 0x22Cu, kTutorial = 0x232u;
constexpr std::array<uint32_t, 7> kBytes{kEasy, kNoComputerTrades, kBankruptcies, kOnlyBlocks, kOrderAsPicked, kVacantPlots, kTutorial};
constexpr uint32_t kDefaults = 0x80436240u, kDefaultsSize = 0x24u;    // for each map: the target, a flag, the ready cash
constexpr uint32_t kEasyMaps = 21;
constexpr uint32_t kTitle = 1, kBoardList = 7, kStart = 10, kMainMenu = 12;

struct Own {    // the player's settings, while a setup takes their place
    uint32_t map, target;
    std::array<uint8_t, kBytes.size()> bytes;
};

std::optional<Setup> g_setup;
uint32_t g_map = 0;
bool g_ready = false;      // the next match is the one it is meant for
bool g_playing = false;
bool g_over = false;       // the match has been played
std::optional<Own> g_own;

uint32_t Selection() {
    const uint32_t flags = Memory::Read32(kVolatile);
    return flags == 0 ? 0 : flags + kSelection;
}

void Write() {
    const uint32_t at = Selection();
    if (at == 0) return;
    const auto put = [&](uint32_t offset, int value) { Memory::Write8(at + offset, static_cast<uint8_t>(value)); };
    Memory::Write32(at + kMap, g_map);
    Memory::Write32(at + kTarget, static_cast<uint32_t>(g_setup->target));
    put(kEasy, g_setup->rules == matchsetup::Rules::Easy);
    put(kNoComputerTrades, !g_setup->computerTrades);
    put(kBankruptcies, g_setup->bankruptcies);
    put(kOnlyBlocks, g_setup->arcade == matchsetup::Arcade::RoundTheBlocks);
    put(kOrderAsPicked, g_setup->turnOrder == matchsetup::TurnOrder::AsPicked);
    put(kVacantPlots, static_cast<int>(g_setup->vacantPlots));
    put(kTutorial, 0);
}

// Puts the board that came with a setup in a folder of its own, and has the game know it without listing it.
std::string Lend(const Setup& setup) {
    uint64_t hash = 0xCBF29CE484222325u;    // FNV-1a
    const auto add = [&](const auto& bytes) {
        for (const auto byte : bytes) hash = (hash ^ static_cast<uint8_t>(byte)) * 0x100000001B3u;
        hash = (hash ^ 0x100u) * 0x100000001B3u;
    };
    add(setup.customBoard->settings);
    for (const auto& [name, bytes] : setup.customBoard->layouts) {
        add(name);
        add(bytes);
    }
    std::string name;
    for (int shift = 60; shift >= 0; shift -= 4) name += "0123456789abcdef"[hash >> shift & 15];
    const fs::path folder = RuntimeConfigFile::ResolveConfigPath().parent_path() / "match-boards" / name;
    std::error_code error;
    fs::create_directories(folder, error);
    const auto save = [&](const std::string& file, const char* data, size_t size) {
        std::ofstream out(folder / RuntimeConfigFile::PathFromUtf8(file), std::ios::binary);
        out.write(data, static_cast<std::streamsize>(size));
        return static_cast<bool>(out.flush());
    };
    bool saved = save("board.yaml", setup.customBoard->settings.data(), setup.customBoard->settings.size());
    for (const auto& [layout, bytes] : setup.customBoard->layouts)
        saved = saved && save(layout + ".frb", reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (!saved) return "The board could not be saved.";
    return CustomBoards::Lend(folder, setup.rules == matchsetup::Rules::Easy, &g_map);
}

uint32_t Defaults(matchsetup::Rules rules, int board) {
    return kDefaults + (static_cast<uint32_t>(board) + (rules == matchsetup::Rules::Easy ? kEasyMaps : 0)) * kDefaultsSize;
}

void PutBack() {
    if (g_playing) {
        FsMods::PutBack();
        FsSpeed::ClearShared();
        FsTrades::ClearForMatch();
    }
    g_playing = false;
}
} // namespace

std::string Use(const Setup& setup, From from) {
    Clear();
    if (std::string problem = matchsetup::check(setup); !problem.empty()) return problem;
    if (setup.customBoard) {
        if (std::string problem = Lend(setup); !problem.empty()) return problem;
    } else {
        g_map = static_cast<uint32_t>(setup.board) + (setup.rules == matchsetup::Rules::Easy ? kEasyMaps : 0);
    }
    std::vector<FsMods::Script> scripts;
    for (const auto& mod : setup.mods) scripts.push_back({mod.name, mod.source});
    if (std::string problem = FsMods::Prepare(scripts); !problem.empty()) return problem;

    if (const uint32_t at = Selection()) {
        g_own = Own{Memory::Read32(at + kMap), Memory::Read32(at + kTarget), {}};
        for (size_t i = 0; i < kBytes.size(); ++i) g_own->bytes[i] = Memory::Read8(at + kBytes[i]);
    }
    g_setup = setup;
    g_ready = from == From::NextMatch;
    g_over = false;
    Write();    // the menus on the way look different for the two sets of rules
    return {};
}

void Clear() {
    PutBack();
    if (const uint32_t at = Selection(); at != 0 && g_own) {
        Memory::Write32(at + kMap, g_own->map);
        Memory::Write32(at + kTarget, g_own->target);
        for (size_t i = 0; i < kBytes.size(); ++i) Memory::Write8(at + kBytes[i], g_own->bytes[i]);
    }
    if (g_setup && g_setup->customBoard) CustomBoards::TakeBack();
    g_own.reset();
    g_setup.reset();
    g_ready = g_over = false;
}

const Setup* Current() { return g_playing ? &*g_setup : nullptr; }

Setup Chosen() {
    if (g_playing) return *g_setup;
    Setup setup;
    const uint32_t at = Selection();
    if (at == 0) return setup;
    const auto get = [&](uint32_t offset) { return static_cast<int>(Memory::Read8(at + offset)); };
    const bool easy = get(kEasy) != 0;
    setup.name = "Free Play";
    setup.rules = easy ? matchsetup::Rules::Easy : matchsetup::Rules::Standard;
    setup.board = static_cast<int>(Memory::Read32(at + kMap)) - static_cast<int>(easy ? kEasyMaps : 0);
    setup.target = static_cast<int>(Memory::Read32(at + kTarget));
    setup.computerTrades = get(kNoComputerTrades) == 0;
    setup.bankruptcies = get(kBankruptcies);
    setup.arcade = get(kOnlyBlocks) != 0 ? matchsetup::Arcade::RoundTheBlocks : matchsetup::Arcade::All;
    setup.turnOrder = get(kOrderAsPicked) != 0 ? matchsetup::TurnOrder::AsPicked : matchsetup::TurnOrder::Drawn;
    if (!easy) setup.vacantPlots = static_cast<matchsetup::VacantPlots>(get(kVacantPlots) & 3);
    setup.speed = FsSpeed::HostSpeed();
    setup.tradeOffers = FsTrades::Limit();
    if (const auto files = CustomBoards::FilesOf(Memory::Read32(at + kMap)); !files.empty()) {
        setup.board = 0;
        setup.customBoard.emplace();
        for (const auto& file : files) {
            std::ifstream in(file.path, std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(in), {}};
            if (file.path.extension() == ".frb")
                setup.customBoard->layouts[RuntimeConfigFile::PathToUtf8(file.path.stem())].assign(bytes.begin(), bytes.end());
            else setup.customBoard->settings = bytes;
        }
    }
    for (const auto& script : FsMods::Scripts()) setup.mods.push_back({script.name, script.source});
    return setup;
}

int UsualTarget(matchsetup::Rules rules, int board) { return static_cast<int>(Memory::Read32(Defaults(rules, board))); }
int UsualCash(matchsetup::Rules rules, int board) { return static_cast<int>(Memory::Read32(Defaults(rules, board) + 8)); }

Setup Fresh(matchsetup::Rules rules, int board) {
    Setup setup;
    setup.rules = rules;
    setup.board = board;
    setup.target = UsualTarget(rules, board);
    setup.speed = FsSpeed::HostSpeed();
    setup.tradeOffers = FsTrades::Limit();
    return setup;
}

matchsetup::CustomBoard Whole(boardfile::BoardSettings settings, const std::vector<boardfile::Board>& layouts) {
    matchsetup::CustomBoard whole;
    settings.layoutFiles.clear();
    for (size_t i = 0; i < layouts.size(); ++i) {
        const std::string name = "layout" + std::to_string(i + 1);
        settings.layoutFiles.push_back(name);
        whole.layouts[name] = boardfile::writeBoard(layouts[i]).bytes;
    }
    whole.settings = boardfile::writeSettings(settings);
    return whole;
}

std::string BoardName(const Setup& setup) {
    if (!setup.customBoard) return matchsetup::boardNames()[static_cast<size_t>(setup.board)];
    const auto read = boardfile::readSettings(setup.customBoard->settings);
    const std::string name = read.settings ? boardfile::textFor(read.settings->name, FsGuest::Language()) : std::string();
    return name.empty() ? "Custom board" : name;
}

uint32_t LeavingFor(uint32_t scene) {
    if (!g_setup) return scene;
    if (g_over || scene == kMainMenu || scene == kTitle) {
        Clear();
        return scene;
    }
    if (scene != kBoardList) return scene;
    g_ready = true;
    Write();
    return kStart;
}

void MatchStarting() {
    if (!g_setup) return;
    if (!g_ready) {    // a match that was saved earlier, for example
        Clear();
        return;
    }
    Write();
    FsMods::SwapIn();
    FsSpeed::SetShared(g_setup->speed);
    if (g_setup->chat) FsChatter::SetShared(*g_setup->chat);
    if (!FsTrades::IsSetForMatch()) FsTrades::SetForMatch(g_setup->tradeOffers);    // a replay goes by its log
    g_playing = true;
    g_ready = false;
    RT_LOG(RT_TAG_RUNTIME) << "Match by the setup \"" << g_setup->name << "\"" << std::endl;
}

void MatchEnding() {
    if (!g_playing) return;
    PutBack();
    g_over = true;    // the results still need to know the board and the rules
}

uint32_t ReadyCash(uint32_t cash) { return g_playing && g_setup->cash ? static_cast<uint32_t>(*g_setup->cash) : cash; }

} // namespace FsMatchSetup
