// Puts custom boards in the game, next to the original ones.
//
// The game knows a board by its map number, and looks everything about it up in tables on the disc: 0 to 20 for the
// Standard Rules, 21 to 41 for the Easy Rules, then a few for testing. Custom boards get numbers above those. Each
// lookup has a wrapper here that answers for the custom numbers and leaves the others to the game, so an original
// board never takes a different path. Where a custom board has nothing of its own, it borrows from an original board,
// its "stand-in". Its own music and background are played and shown by fs_board_media.cpp.
//
// The saved records have room for the 18 original boards only, and the game treats any other number as board 0. So
// nothing about a custom board is written to them.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
//
// What the tables mean, the numbers of the music and the default venture cards come from Custom Street Map Manager,
// https://github.com/FortuneStreetModding/csmm-qt (GPL-3.0, by its contributors).
#include "custom_boards.h"
#include "fs_board_names.h"
#include "fs_board_browser.h"
#include "fs_dice.h"
#include "fs_downloads.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>

#include <imgui.h>

#include "abi_bridge.h"
#include "boardfile/edit.h"
#include "boardfile/io.h"
#include "fs_big_saves.h"
#include "fs_board_media.h"
#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_match_entry.h"
#include "fs_match_setup.h"
#include "fs_replay.h"
#include "fs_saved_matches.h"
#include "fs_prompts.h"
#include "fs_results_page.h"
#include "fs_test_mode.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "matchsetup/setup.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace fs = std::filesystem;

namespace CustomBoards {
namespace {

using ::GuestFunctions::Entry;
using ::GuestFunctions::NextTranslation;

// ---- the boards ----

struct CustomBoard {
    std::string name;       // of its folder
    fs::path folder;
    fs::path mediaFolder;   // where its music and background are, if not in its folder
    std::string stamp;      // names, sizes and times of its files, to notice changes
    bool present = false;   // still in the folder
    std::string problem;    // why it can't be played; empty if it can
    boardfile::BoardSettings settings;
    std::vector<boardfile::Board> layouts;
    uint32_t standIn = 0;   // the original board that it borrows from

    const fs::path& Media() const { return mediaFolder.empty() ? folder : mediaFolder; }
    bool Playable() const { return present && problem.empty(); }
};

// A board keeps its place, and so its number, until the game closes.
std::vector<std::unique_ptr<CustomBoard>> g_boards;
// A board from another folder, for one match. It is never in the list.
std::unique_ptr<CustomBoard> g_lent;
bool g_scanned = false;
std::optional<Playing> g_playing;

// The game sometimes takes a map number modulo 21 to treat the two sets of rules alike: the computer players then
// say something about that board. 18, 19 and 20 are the practice boards, which nobody has anything to say about.
constexpr uint32_t kFirstId = 21 * 5 + 18;
constexpr uint32_t kLentId = kFirstId;    // the listed boards come after it
uint32_t IdOf(size_t index) { return static_cast<uint32_t>(kFirstId + (index + 1) / 3 * 21 + (index + 1) % 3); }

CustomBoard* Find(uint32_t id) {
    if (id == kLentId) return g_lent.get();
    if (id < kFirstId || (id - kFirstId) % 21 > 2) return nullptr;
    const size_t index = (id - kFirstId) / 21 * 3 + (id - kFirstId) % 21 - 1;
    return index < g_boards.size() ? g_boards[index].get() : nullptr;
}

// The last place in the list is not a board: it opens the window that downloads some.
constexpr uint32_t kGetMore = 0x00100000u;

// ---- the original boards ----

constexpr uint32_t kMapTable = 0x80428CC8u, kMapSize = 0x38u;    // 48 of them
constexpr uint32_t kOriginals = 18, kEasy = 21;                  // without the practice boards; where the easy set starts

std::string ReadText(uint32_t address) {
    std::string text;
    while (const char c = static_cast<char>(Memory::Read8(address++))) text += c;
    return text;
}

std::string BackgroundOf(uint32_t map) { return ReadText(Memory::Read32(kMapTable + map * kMapSize + 0xCu)); }

// Community backgrounds are often a changed copy of an original one and keep its name, such as "bg109alt".
uint32_t FindStandIn(const boardfile::BoardSettings& settings) {
    const uint32_t first = settings.rules == boardfile::RuleSet::Easy ? kEasy : 0;
    for (const bool exact : {true, false})
        for (const uint32_t start : {first, first ^ kEasy})
            for (uint32_t map = start; map <= start + kOriginals; ++map) {
                const std::string name = BackgroundOf(map);
                if (exact ? settings.background == name : settings.background.rfind(name, 0) == 0) return map;
            }
    return first + (settings.theme == boardfile::Theme::Mario ? 0 : 9);    // Yoshi's Island, Castle Trodain
}

// Which of the 18 pictures in the list.
uint32_t IconOf(const CustomBoard& board) {
    if (board.settings.mapIcon.rfind("p_bg_", 0) == 0)
        for (uint32_t map = 0; map < kOriginals; ++map)
            if (board.settings.mapIcon == "p_" + BackgroundOf(map).insert(2, "_")) return map;
    const uint32_t map = board.standIn % kEasy;
    return map < kOriginals ? map : board.settings.theme == boardfile::Theme::Mario ? 0 : 9;
}

// Places in the game's table of music, or -1.
int MusicIndex(std::string_view name) {
    constexpr std::pair<std::string_view, int> kMusic[] = {
        {"BGM_MAP_CIRCUIT", 0}, {"BGM_MAP_PEACH", 1}, {"BGM_MAP_KOOPA", 2}, {"BGM_MAP_GHOSTSHIP", 3},
        {"BGM_MAP_MAJINZOU", 4}, {"BGM_MAP_SINOKAZAN", 5}, {"BGM_MAP_SLABACCA", 6}, {"BGM_MAP_KANDATA", 7},
        {"BGM_MAP_KANDATA_old", 8}, {"BGM_MAP_ALEFGARD", 9}, {"BGM_MAP_ALEFGARD_old", 10}, {"BGM_MAP_YOSHI", 11},
        {"BGM_MAP_STADIUM", 12}, {"BGM_MAP_DOLPIC", 13}, {"BGM_MAP_SMB", 14}, {"BGM_MAP_STARSHIP", 15},
        {"BGM_MAP_EGG", 16}, {"BGM_MAP_TRODAIN", 17}, {"BGM_MAP_TRODAIN_old", 18}, {"BGM_MAP_DHAMA", 19},
        {"BGM_MAP_DHAMA_old", 20}, {"BGM_MAP_ANGEL", 21}, {"BGM_MENU", 22}, {"BGM_GOALPROP", 23}, {"BGM_WINNER", 24},
        {"BGM_CHANCECARD", 25}, {"BGM_STOCK", 26}, {"BGM_AUCTION", 27}, {"BGM_CASINO_SLOT", 28},
        {"BGM_CASINO_BLOCK", 29}, {"BGM_CASINO_RACE", 32}, {"BGM_TITLE", 33}, {"BGM_SAVELOAD", 35},
        {"BGM_SAVELOAD_old", 36}, {"BGM_WIFI", 37}, {"BGM_ENDING", 39},
    };
    for (const auto& [known, index] : kMusic)
        if (known == name) return index;
    return -1;
}

// ---- reading the folder ----

// The first thing about a board that this version of the game can't do, or nothing.
std::string FindProblem(const boardfile::PackageResult& package) {
    using boardfile::Severity;
    for (const auto& issue : package.issues)
        if (issue.severity == Severity::Error) return issue.message;
    if (!package.ok()) return "It could not be read.";
    // A switch that counts past the last layout goes through all of them, so that is no reason to refuse a board.
    for (const auto& issue :
         boardfile::checkBoard(package.layouts, GameLimits(), package.settings->rules))
        if (issue.severity == Severity::Error && issue.code != boardfile::IssueCode::SwitchCycleTooLong)
            return issue.message;
    return {};
}

// The lift of Yoshi's Island and the Magmalice of Mt. Magmageddon are models in those boards' backgrounds. The theme
// says which one the game makes for a lift square, and without the model it stops while the match loads.
std::string FindMissingLift(const CustomBoard& board) {
    const bool rides = std::any_of(board.layouts.begin(), board.layouts.end(), [](const boardfile::Board& layout) {
        return std::any_of(layout.squares.begin(), layout.squares.end(),
                           [](const boardfile::Square& s) { return s.type == boardfile::SquareType::LiftStart; });
    });
    if (!rides) return {};
    const bool mario = board.settings.theme == boardfile::Theme::Mario;
    const auto own = BoardMedia::OwnBackgroundHas(board.Media(), board.settings.background, mario ? "obj_lift01" : "mb_dq_ldv");
    if (own.value_or(BackgroundOf(board.standIn) == (mario ? "bg001" : "bg104"))) return {};
    return mario ? "Its lift squares need the background bg001 (Yoshi's Island), or one with the same lift."
                 : "Its Magmalice squares need the background bg104 (Mt. Magmageddon), or one with the same Magmalice.";
}

std::string StampOf(const fs::path& folder) {
    std::vector<std::string> files;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const std::string extension = it->path().extension().string();
        if (extension != ".yaml" && extension != ".yml" && extension != ".frb" && extension != ".cmpres" &&
            extension != ".scene")
            continue;
        std::error_code ignored;
        files.push_back(RuntimeConfigFile::PathToUtf8(it->path().filename()) + ' ' +
                        std::to_string(it->file_size(ignored)) + ' ' +
                        std::to_string(static_cast<long long>(
                            it->last_write_time(ignored).time_since_epoch().count())));
    }
    std::sort(files.begin(), files.end());
    std::string stamp;
    for (const auto& file : files) stamp += file + '\n';
    return stamp;
}

void Read(CustomBoard& board) {
    boardfile::PackageResult package = boardfile::loadPackage(RuntimeConfigFile::PathToUtf8(board.folder));
    board.problem = FindProblem(package);
    if (package.settings) board.settings = std::move(*package.settings);
    board.layouts = std::move(package.layouts);
    // The game would take whatever follows the squares in its memory for the one that is missing.
    int warps = 0;
    for (boardfile::Board& layout : board.layouts) warps += boardfile::repairWarps(layout);
    if (warps != 0)
        RT_LOG(RT_TAG_RUNTIME) << "Board " << board.name << ": " << warps << " back streets or alley doors led to no square" << std::endl;
    board.standIn = FindStandIn(board.settings);
    if (board.problem.empty()) board.problem = FindMissingLift(board);
    if (!board.problem.empty())
        RT_LOG(RT_TAG_RUNTIME) << "Board " << board.name << " can't be played: " << board.problem << std::endl;
}

void Scan() {
    g_scanned = true;
    for (auto& board : g_boards) board->present = false;
    std::error_code error;
    fs::create_directories(Folder(), error);
    std::vector<fs::path> folders;
    for (fs::directory_iterator it(Folder(), error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_directory(ignored)) folders.push_back(it->path());
    }
    std::sort(folders.begin(), folders.end());
    for (const auto& folder : folders) {
        const std::string stamp = StampOf(folder);
        if (stamp.empty()) continue;
        const std::string name = RuntimeConfigFile::PathToUtf8(folder.filename());
        auto it = std::find_if(g_boards.begin(), g_boards.end(), [&](const auto& board) { return board->name == name; });
        if (it == g_boards.end()) {
            g_boards.push_back(std::make_unique<CustomBoard>());
            it = g_boards.end() - 1;
            (*it)->name = name;
            (*it)->folder = folder;
        }
        (*it)->present = true;
        if ((*it)->stamp == stamp) continue;
        (*it)->stamp = stamp;
        Read(**it);
    }
}

// ---- texts and tables for the game ----

// The game leaves 0x80002000 to 0x80003000 alone: on a Wii, only loaders and debuggers use it. (It does write a
// little between 0x80001CE8 and 0x80001E8C.)
constexpr uint32_t kSwitchTables = 0x80002000u, kSwitchTableSize = 0x40u, kSwitchTablePoints = 5;
constexpr uint32_t kMostSwitchPoints = 128;    // one for each square, in g_switchTable
constexpr uint32_t kLoopTables = 0x80002100u, kLoopTableSize = 0x10u;
constexpr uint32_t kTables = 4;                                              // one per board, for the last few
constexpr uint32_t kCardTable = 0x80002140u;
constexpr uint32_t kMessageNode = 0x800021D0u;
constexpr uint32_t kTexts = 0x80002200u, kTextsEnd = 0x80003000u;

} // namespace

// Texts are written one after another, and over the oldest when the room is used up. A text that is still there is
// not written again. The screens only hold on to a few at a time.
uint32_t PutText(const std::string& text) {
    struct Kept { uint32_t address; std::string text; };
    static std::deque<Kept> kept;
    static uint32_t next = kTexts;
    for (const Kept& one : kept)
        if (one.text == text) return one.address;
    const uint32_t size = static_cast<uint32_t>(text.size()) + 1;
    if (next + size > kTextsEnd) next = kTexts;
    const uint32_t address = next, end = next + size;
    kept.erase(std::remove_if(kept.begin(), kept.end(), [&](const Kept& one) {
        return one.address < end && address < one.address + one.text.size() + 1;
    }), kept.end());
    for (uint32_t i = 0; i < size; ++i) Memory::Write8(address + i, static_cast<uint8_t>(text.c_str()[i]));
    kept.push_back({address, text});
    next = end;
    return address;
}

namespace {

// Text from a board's settings as one of the game's messages. "<n>" is a new line. Other tags stand for things in
// the match, so a "<" that a stranger wrote must not start one.
std::string MessageText(const std::string& text, size_t most = 500) {
    std::string out;
    for (size_t i = 0; i < text.size() && out.size() < most; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (text.compare(i, 3, "<n>") == 0) { out += "<n>"; i += 2; }
        else if (c == '\n') out += "<n>";
        else if (c == '<') out += '(';
        else if (c == '>') out += ')';
        else if (c >= ' ') out += static_cast<char>(c);
    }
    if (out.size() >= most)    // not in the middle of a letter
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0u) == 0x80u) out.pop_back();
    if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0u) out.pop_back();
    return out;
}

// The names of districts and shops go into the game's messages, and through a small piece of its memory on the way.
boardfile::BoardSettings WithSafeNames(boardfile::BoardSettings settings) {
    constexpr size_t kMostName = 100;
    for (auto& [language, names] : settings.districtNames)
        for (std::string& name : names) name = MessageText(name, kMostName);
    for (auto& [language, names] : settings.shopNames)
        for (auto& [model, name] : names) name = MessageText(name, kMostName);
    return settings;
}

// Message numbers for custom boards: two per board.
constexpr uint32_t kFirstMessage = 0x40000000u;
enum class Text : uint32_t { Name, Description };
uint32_t MessageId(uint32_t map, Text which) { return kFirstMessage + map * 2 + static_cast<uint32_t>(which); }

std::string InLanguage(std::initializer_list<std::pair<std::string_view, const char*>> texts) {
    const std::string language = FsGuest::Language();
    for (const auto& [name, text] : texts)
        if (name == language) return text;
    return texts.begin()->second;
}

// The game's texts for a board that is still locked: its name and a line that takes the place of its numbers.
constexpr uint32_t kUnknownName = 0x112Cu, kUnknownAmount = 0x112Du;
bool g_describingGetMore = false;

// The address of a text of ours, or 0 if it is one of the game's own messages.
uint32_t FindMessage(uint32_t message) {
    if (const std::string* text = FsGameMenu::FindText(message)) return PutText(MessageText(*text));
    if (const std::string* text = FsResultsPage::FindText(message)) return PutText(*text);
    if (g_describingGetMore && (message == kUnknownName || message == kUnknownAmount))
        return PutText(message == kUnknownAmount ? "-"
                                                 : InLanguage({{"en", "Get more boards"},
                                                               {"fr", "Plus de plateaux"},
                                                               {"es", "Más tableros"},
                                                               {"de", "Mehr Spielpläne"},
                                                               {"it", "Altri tabelloni"}}));
    if (message == MessageId(kGetMore, Text::Description))
        return PutText(InLanguage({{"en", "Get more boards: Download boards made by other players."},
                                   {"fr", "Plus de plateaux : téléchargez des plateaux créés par d'autres joueurs."},
                                   {"es", "Más tableros: descarga tableros creados por otros jugadores."},
                                   {"de", "Mehr Spielpläne: Lade Spielpläne anderer Spieler herunter."},
                                   {"it", "Altri tabelloni: scarica tabelloni creati da altri giocatori."}}));
    if (message < kFirstMessage) return 0;
    const CustomBoard* board = Find((message - kFirstMessage) / 2);
    if (!board) return 0;
    const bool name = (message - kFirstMessage) % 2 == static_cast<uint32_t>(Text::Name);
    const std::string language = FsGuest::Language();
    std::string title = boardfile::textFor(board->settings.name, language);
    if (title.empty()) title = board->name;
    if (name) return PutText(MessageText(title));
    // The game's own descriptions scroll past as "Castle Trodain: The tranquil domain of King Trode."
    const std::string description = boardfile::textFor(board->settings.description, language);
    return PutText(MessageText(description.empty() ? title : title + ": " + description));
}

// ---- calling the game ----

// Calls a function of the game from inside a wrapper and puts the registers back that the wrapper still needs.
uint32_t Call(CpuContext* ctx, Entry function, std::initializer_list<uint32_t> arguments) {
    std::array<uint32_t, 13> registers;
    for (size_t i = 0; i < registers.size(); ++i) registers[i] = ctx->gpr[i];
    const uint32_t lr = ctx->lr;
    size_t r = 3;
    for (const uint32_t argument : arguments) ctx->gpr[r++] = argument;
    (*function)(ctx);
    const uint32_t result = ctx->gpr[3];
    for (size_t i = 0; i < registers.size(); ++i)
        if (i != 1 && i != 2) ctx->gpr[i] = registers[i];
    ctx->lr = lr;
    return result;
}

// Flag::Volatile::GetGameSelectInfo: what was chosen for the match. The map number is 0x214 into it.
constexpr uint32_t kSelectedMap = 0x214, kSelectedRules = 0x226;    // the rules: 1 for the easy ones
uint32_t SelectInfo(CpuContext* ctx) {
    static const Entry get = NextTranslation(0x800113F0u);
    return Call(ctx, get, {});
}

// Game::GameSequenceDataAdapter::GetGameRuleType: 0 for the Easy Rules.
bool EasyRules(CpuContext* ctx) {
    static const Entry get = NextTranslation(0x8020CAF4u);
    return Call(ctx, get, {}) == 0;
}

// ---- the extra files on the disc ----

constexpr uint32_t kSlots = 16, kLayouts = 4;    // boards that can be in use at a time; the preview loads ahead
std::array<std::array<uint8_t, kDiscFileSize>, kSlots * kLayouts> g_files;

std::string FileName(uint32_t slot, uint32_t layout) {
    return "custom_" + std::to_string(slot) + "_" + std::to_string(layout);
}

// Puts one layout of a board on the disc, and gives the name to load it by. 0 if there is no such layout.
uint32_t PutLayout(const CustomBoard& board, uint32_t id, uint32_t layout) {
    if (layout >= board.layouts.size() || layout >= kLayouts) return 0;
    const auto written = boardfile::writeBoard(board.layouts[layout]);
    const size_t size = boardfile::gameDataSize(board.layouts[layout].squares.size());
    if (!written.ok() || size > kDiscFileSize || written.bytes.size() < size) return 0;
    const uint32_t slot = id % kSlots;
    auto& file = g_files[slot * kLayouts + layout];
    file.fill(0);
    std::copy_n(written.bytes.begin(), size, file.begin());
    return PutText(FileName(slot, layout));
}

// ---- quick saves ----

// A quick save has one byte for the map number. It gets the stand-in's number, so a game that knows nothing of
// custom boards still finds a board there, and the unused end of the match data says which custom board it really is.
// The mark covers the match data, so a later quick save of an original board in the same place never matches it.
constexpr uint32_t kSaveData = 0x804AC788u, kUserSize = 0xE780u, kFirstSuspend = 0x1E98u, kSuspendSize = 0x3240u;
constexpr uint32_t kSuspendMatch = 8, kSuspendMark = kSuspendMatch + 0x2FF0u, kSuspendMap = 0x3008u;

uint32_t SuspendAddress(uint32_t user, uint32_t slot) {
    return kSaveData + user * kUserSize + kFirstSuspend + slot * kSuspendSize;
}

uint32_t Hash(uint32_t hash, const uint8_t* bytes, size_t size) {    // FNV-1a
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}
constexpr uint32_t kHashStart = 2166136261u;

uint32_t HashMatch(uint32_t suspend) {
    constexpr uint32_t kSize = kSuspendMark - kSuspendMatch;
    return Hash(kHashStart, Memory::GetPointer(suspend + kSuspendMatch, kSize), kSize);
}

std::array<uint32_t, 4> SuspendMark(uint32_t match, const CustomBoard& board) {
    const auto* name = reinterpret_cast<const uint8_t*>(board.name.data());
    uint32_t squares = kHashStart;
    for (const auto& layout : board.layouts) {
        const auto written = boardfile::writeBoard(layout);
        squares = Hash(squares, written.bytes.data(),
                       std::min(written.bytes.size(), boardfile::gameDataSize(layout.squares.size())));
    }
    return {match, Hash(kHashStart, name, board.name.size()), Hash(~kHashStart, name, board.name.size()), squares};
}

struct Suspended {
    bool custom = false;    // the quick save is of a custom board
    uint32_t map = 0;       // its number now, or 0 if the board is gone or its squares have changed
};

Suspended FindSuspended(uint32_t suspend) {
    std::array<uint32_t, 4> mark;
    for (uint32_t i = 0; i < 4; ++i) mark[i] = Memory::Read32(suspend + kSuspendMark + i * 4);
    if (mark[0] != HashMatch(suspend)) return {};
    if (!g_scanned) Scan();
    for (size_t i = 0; i < g_boards.size(); ++i)
        if (g_boards[i]->Playable() && SuspendMark(mark[0], *g_boards[i]) == mark) return {true, IdOf(i)};
    if (g_lent && g_lent->Playable() && SuspendMark(mark[0], *g_lent) == mark) return {true, kLentId};
    return {true, 0};
}

// Set while the game draws the icon of a custom board, whose picture belongs to an original board.
bool g_drawingIcon = false;

} // namespace

// ---- for the rest of the program ----

// fs_event_squares.cpp, fs_board_layouts.cpp and fs_board_rules.cpp do what a disc patched by CSMM can. For large boards
// there are fs_big_boards.cpp, fs_big_saves.cpp and fs_district_overview.cpp.
boardfile::Limits GameLimits() { return boardfile::Limits::csmm().withBigBoardFixes(); }

fs::path Folder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "boards"; }
void Rescan() { Scan(); }
std::string Problem(const fs::path& folder) {
    for (const auto& board : g_boards)
        if (board->present && board->folder.filename() == folder.filename()) return board->problem;
    return {};
}

// The files come from someone else's computer. Only a board's settings and layouts are taken: the readers check those
// fully, while music and backgrounds go to parts of the game that trust them. A link could lead to any other file.
std::string FindUnsafe(const fs::path& folder) {
    constexpr int kMostFiles = 256;    // the settings and 255 layouts
    constexpr uintmax_t kLargest = 1u << 20;
    std::error_code error;
    if (fs::symlink_status(folder, error).type() != fs::file_type::directory) return "The board's folder is missing.";
    int files = 0;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        const std::string extension = it->path().extension().string();
        if (it->symlink_status(ignored).type() != fs::file_type::regular ||
            (extension != ".yaml" && extension != ".yml" && extension != ".frb"))
            return "The board's folder holds something other than settings and layouts.";
        if (it->file_size(ignored) > kLargest) return "One of the board's files is too large.";
        if (++files > kMostFiles) return "The board has too many files.";
    }
    return error ? "The board's folder could not be read." : "";
}

// The player's own copy of a board, for its music and background: the same squares, and the same names for those.
fs::path FindOwnMedia(const CustomBoard& board) {
    const auto tracks = [](const CustomBoard& of) {
        std::vector<std::string> names{of.settings.background};
        for (const auto& [use, list] : of.settings.music)
            for (const boardfile::MusicTrack& track : list) names.push_back(use + ' ' + track.file);
        return names;
    };
    if (!g_scanned) Scan();
    for (const auto& own : g_boards)
        if (own->Playable() && own->layouts == board.layouts && tracks(*own) == tracks(board)) return own->folder;
    return {};
}

std::string Lend(const fs::path& folder, bool easy, uint32_t* map) {
    TakeBack();
    auto board = std::make_unique<CustomBoard>();
    board->name = RuntimeConfigFile::PathToUtf8(folder.filename());
    board->folder = folder;
    board->problem = FindUnsafe(folder);
    if (board->problem.empty()) Read(*board);
    if (!board->layouts.empty()) {
        board->mediaFolder = FindOwnMedia(*board);
        if (!board->mediaFolder.empty()) Read(*board);    // the background may bring the lift that it needs
    }
    if (!board->problem.empty()) return board->problem;
    // The board was checked for its own rules. Under the other ones it can stop the game.
    if ((board->settings.rules == boardfile::RuleSet::Easy) != easy)
        return easy ? "The board is made for Standard Rules, but the match is played by Easy Rules."
                    : "The board is made for Easy Rules, but the match is played by Standard Rules.";
    board->present = true;
    g_lent = std::move(board);
    *map = kLentId;
    return {};
}

// The board itself stays until another one is lent: the game may still ask about the match that just ended.
void TakeBack() {
    if (g_lent) g_lent->present = false;
}

std::vector<BoardFile> FilesOf(uint32_t map) {
    std::vector<BoardFile> files;
    const CustomBoard* board = Find(map);
    if (!board) return files;
    const auto add = [&](const fs::path& path) {
        std::error_code error;
        const uintmax_t size = fs::file_size(path, error);
        if (!error) files.push_back({path, static_cast<uint64_t>(size)});
    };
    std::error_code error;
    for (fs::directory_iterator it(board->folder, error), end; !error && it != end; it.increment(error)) {
        const std::string extension = it->path().extension().string();
        if (extension == ".yaml" || extension == ".yml") add(it->path());
    }
    std::vector<std::string> layouts = board->settings.layoutFiles;
    std::sort(layouts.begin(), layouts.end());
    layouts.erase(std::unique(layouts.begin(), layouts.end()), layouts.end());
    for (const std::string& name : layouts) add(board->folder / RuntimeConfigFile::PathFromUtf8(name + ".frb"));
    return files;
}

std::vector<Listed> List() {
    Scan();
    std::vector<Listed> list;
    for (const auto& board : g_boards)
        if (board->Playable()) list.push_back({board->settings, board->layouts});
    return list;
}

std::vector<Choice> Choices() {
    Scan();
    const std::string language = FsGuest::Language();
    std::vector<Choice> choices;
    for (size_t i = 0; i < g_boards.size(); ++i) {
        const CustomBoard& board = *g_boards[i];
        if (!board.Playable()) continue;
        const std::string name = boardfile::textFor(board.settings.name, language);
        choices.push_back({IdOf(i), name.empty() ? board.name : name, board.settings.rules == boardfile::RuleSet::Easy});
    }
    std::ranges::sort(choices, {}, &Choice::name);
    return choices;
}

uint32_t MapIn(const fs::path& folder) {
    std::error_code error;
    for (size_t i = 0; i < g_boards.size(); ++i)
        if (g_boards[i]->Playable() && fs::equivalent(g_boards[i]->folder, folder, error)) return IdOf(i);
    return 0;
}

std::optional<Listed> Look(uint32_t map) {
    const CustomBoard* board = Find(map);
    return board == nullptr ? std::nullopt : std::optional<Listed>{{board->settings, board->layouts}};
}

uint32_t g_chooseNext = 0;
std::optional<uint8_t> g_ownRules;    // what the player had set, while ChooseNext's board has its own

void ChooseNext(uint32_t map) {
    const CustomBoard* board = Find(map);
    const uint32_t settings = FsMatchEntry::Settings();
    if (board == nullptr || settings == 0) return;
    g_chooseNext = map;
    if (!g_ownRules) g_ownRules = Memory::Read8(settings + kSelectedRules);
    Memory::Write8(settings + kSelectedRules, board->settings.rules == boardfile::RuleSet::Easy ? 1 : 0);
}

void MenuOpens(uint32_t scene) {
    constexpr uint32_t kTitle = 1, kSaves = 13;    // these and the rules screen have the player choose the rules anew
    const bool anew = scene == kTitle || scene == kSaves || scene == FsGameMenu::kRules;
    if (!anew && scene != FsGameMenu::kMainMenu) return;
    g_chooseNext = 0;
    const auto rules = std::exchange(g_ownRules, std::nullopt);
    if (const uint32_t settings = FsMatchEntry::Settings(); rules && !anew && settings != 0) Memory::Write8(settings + kSelectedRules, *rules);
}

const Playing* Current() { return g_playing ? &*g_playing : nullptr; }
bool IsDownloadEntry(uint32_t map) { return map == kGetMore; }

bool IsCustom(uint32_t map) { return Find(map) != nullptr; }

uint32_t StandIn(uint32_t map) {
    const CustomBoard* board = Find(map);
    return board ? board->standIn : map;
}

std::vector<std::string> DiscFiles() {
    std::vector<std::string> files;
    for (uint32_t slot = 0; slot < kSlots; ++slot)
        for (uint32_t layout = 0; layout < kLayouts; ++layout) files.push_back("/param/" + FileName(slot, layout) + ".frb");
    return files;
}

const uint8_t* DiscFile(const std::string& dvdPath) {
    static const std::vector<std::string> files = DiscFiles();
    if (dvdPath.rfind("/param/custom_", 0) != 0) return nullptr;
    const auto it = std::find(files.begin(), files.end(), dvdPath);
    return it == files.end() ? nullptr : g_files[static_cast<size_t>(it - files.begin())].data();
}

void DrawSettings() {
    if (ImGui::IsWindowAppearing()) Scan();
    int playable = 0;
    for (const auto& board : g_boards) playable += board->Playable();
    ImGui::Text("%d custom boards in the Free Play list.", playable);
    for (const auto& board : g_boards)
        if (board->present && !board->problem.empty())
            ImGui::TextUnformatted(("Left out: " + board->name + ". " + board->problem).c_str());
    ImGui::Separator();
    static const std::string folder = RuntimeConfigFile::PathToUtf8(Folder());
    ImGui::TextUnformatted("Put each board's folder in this one. The list shows the boards made for the rules you play by.");
    ImGui::TextUnformatted(folder.c_str());
}

// ---- the list ----

constexpr uint32_t kPage = 6, kPageTop = 0xC4u, kChosen = 0xC8u;    // in Game::MapSelectUI: the first one on the page, the chosen one

// Has this board chosen, when it is in the list.
void PutChosen(uint32_t self, uint32_t map) {
    const uint32_t list = Memory::Read32(self + 0xB8u), size = Memory::Read32(self + 0xBCu);
    for (uint32_t chosen = 0; chosen < size; ++chosen) {
        if (Memory::Read32(list + chosen * 4) != map) continue;
        const uint32_t top = chosen / kPage * kPage;
        Memory::Write32(self + kChosen, chosen);
        Memory::Write32(self + kPageTop, top);
        Memory::Write32(0x80815C34u, chosen);    // m_select and m_top, which are kept between visits
        Memory::Write32(0x80815C38u, top);
        return;
    }
}

// Game::MapSelectUI::CreateMapList. The list is a std::vector<int>: data at 0xB8, size at 0xBC, capacity at 0xC0.
// Mode 2 is Free Play's list of all boards; the others belong to the Tour. The chosen place in the list is kept
// between visits, and the list may be shorter now.
unsigned g_listVersion = 0;
bool g_offersMore = false;
extern "C" void FS_CreateMapList(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8018757Cu);
    static const Entry allocate = NextTranslation(0x800084D8u), release = NextTranslation(0x80008520u);
    constexpr uint32_t kSelect = 0x80815C34u, kTop = 0x80815C38u;    // m_select and m_top
    const uint32_t self = ctx->gpr[3];
    (*next)(ctx);
    if (Memory::Read32(self + 0xECu) != 2) return;

    Scan();
    const auto rules = EasyRules(ctx) ? boardfile::RuleSet::Easy : boardfile::RuleSet::Standard;
    std::vector<std::pair<std::string, uint32_t>> added;
    for (size_t i = 0; i < g_boards.size(); ++i)
        if (g_boards[i]->Playable() && g_boards[i]->settings.rules == rules)
            added.emplace_back(boardfile::textFor(g_boards[i]->settings.name, "en"), IdOf(i));
    std::sort(added.begin(), added.end());

    static const Entry online = NextTranslation(0x8020E928u);    // IsInWifi
    g_offersMore = Call(ctx, online, {}) == 0;
    if (g_offersMore) added.emplace_back("", kGetMore);
    g_listVersion = FsDownloads::BoardsVersion();

    const uint32_t old = Memory::Read32(self + 0xB8u), size = Memory::Read32(self + 0xBCu);
    const uint32_t total = size + static_cast<uint32_t>(added.size());
    if (!added.empty()) {
        const uint32_t data = Call(ctx, allocate, {total * 4});
        if (data == 0) return;
        for (uint32_t i = 0; i < size; ++i) Memory::Write32(data + i * 4, Memory::Read32(old + i * 4));
        for (uint32_t i = size; i < total; ++i) Memory::Write32(data + i * 4, added[i - size].second);
        Memory::Write32(self + 0xB8u, data);
        Memory::Write32(self + 0xBCu, total);
        Memory::Write32(self + 0xC0u, total);
        if (old != 0) Call(ctx, release, {old});
    }
    for (const uint32_t place : {kSelect, kTop, self + 0xC4u, self + 0xC8u})
        if (static_cast<int32_t>(Memory::Read32(place)) >= static_cast<int32_t>(total)) {
            Memory::Write32(kSelect, 0);
            Memory::Write32(kTop, 0);
            Memory::Write32(self + 0xC4u, 0);
            Memory::Write32(self + 0xC8u, 0);
        }
    if (const uint32_t map = std::exchange(g_chooseNext, 0); map != 0) PutChosen(self, map);
}
REGISTER_NATIVE_WRAPPER_AS(0xF018757C, FS_CreateMapList, "FS_CreateMapList");

// The Game::MapSelectUI that shows all boards.
bool ShowsAll(uint32_t self) { return Memory::Read32(self + 0xECu) == 2; }
uint32_t ChosenMap(uint32_t self) {
    const uint32_t chosen = Memory::Read32(self + kChosen);
    return chosen < Memory::Read32(self + 0xBCu) ? Memory::Read32(Memory::Read32(self + 0xB8u) + chosen * 4) : 0;
}

// Game::MapSelectUI::UpdateButtons puts the page's boards on its six buttons. The original lists fill every page; this
// one may not, and the game would start again with its first boards there, which can't be chosen.
extern "C" void FS_MapUpdateButtons(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80187D44u), setVisible = NextTranslation(0x8006F854u);
    const uint32_t self = ctx->gpr[3];
    (*next)(ctx);
    if (!ShowsAll(self)) return;
    const uint32_t size = Memory::Read32(self + 0xBCu), top = Memory::Read32(self + kPageTop);
    for (uint32_t i = 0; i < kPage; ++i) {
        const uint32_t layout = Memory::Read32(Memory::Read32(self + 0x54u + i * 4) + 0x28u);
        Call(ctx, setVisible, {layout, 0, top + i < size ? 1u : 0u});    // 0: all of it
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF0187D44, FS_MapUpdateButtons, "FS_MapUpdateButtons");

// Game::MapSelectUI::HideInformation, for a board that is still locked and for the entry that is not a board.
extern "C" void FS_MapHideInformation(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801872A8u);
    g_describingGetMore = ShowsAll(ctx->gpr[3]) && ChosenMap(ctx->gpr[3]) == kGetMore;
    (*next)(ctx);
    g_describingGetMore = false;
}
REGISTER_NATIVE_WRAPPER_AS(0xF01872A8, FS_MapHideInformation, "FS_MapHideInformation");

// Makes the list again and stays on the same board, or else near its place.
void RefreshList(CpuContext* ctx, uint32_t self) {
    const uint32_t map = ChosenMap(self), old = Memory::Read32(self + kChosen);
    Call(ctx, FS_CreateMapList, {self});
    const uint32_t list = Memory::Read32(self + 0xB8u), size = Memory::Read32(self + 0xBCu);
    if (size == 0) return;
    PutChosen(self, Memory::Read32(list + std::min(old, size - 1) * 4));
    PutChosen(self, map);
    Call(ctx, FS_MapUpdateButtons, {self});
}

// What the list has, for the board browser.
std::vector<FsBoardBrowser::Listed> InList(uint32_t self) {
    const uint32_t list = Memory::Read32(self + 0xB8u), size = Memory::Read32(self + 0xBCu);
    std::vector<FsBoardBrowser::Listed> boards;
    for (uint32_t i = 0; i < size; ++i) {
        const uint32_t map = Memory::Read32(list + i * 4);
        if (map == kGetMore) continue;
        const CustomBoard* board = Find(map);
        const auto& originals = matchsetup::boardNames();    // the same boards again from kEasy on
        const uint32_t original = map < kEasy ? map : map - kEasy;
        std::string name = board != nullptr ? boardfile::textFor(board->settings.name, FsGuest::Language()) : original < originals.size() ? originals[original] : "";
        if (name.empty()) name = board != nullptr ? board->name : std::to_string(map);
        boards.push_back({map, std::move(name)});
    }
    return boards;
}

// Game::MapSelectUI::UpdateSelect runs in every frame while a board is being chosen. How far it is stands at 0xA0.
extern "C" void FS_MapUpdateSelect(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80187F70u);
    static const Entry isPress = NextTranslation(0x8016C68Cu), playSound = NextTranslation(0x8003CAD0u);
    constexpr uint32_t kStep = 0xA0u, kMoved = 0x489u, kWaiting = 0x491u;
    const uint32_t self = ctx->gpr[3], step = Memory::Read32(self + kStep);
    if (ShowsAll(self) && (step == 0 || step == kWaiting)) {
        if (g_listVersion != FsDownloads::BoardsVersion()) {
            RefreshList(ctx, self);
            Memory::Write32(self + kStep, kMoved);    // the game now shows the chosen board, as after a step
        } else if (ChosenMap(self) == kGetMore && Call(ctx, isPress, {self, 0, 0, 0}) != 0) {
            ctx->fpr[1].d = -1.0;    // the default volume
            Call(ctx, playSound, {self, 1});
            FsBoardBrowser::OpenOverGameList();
            ctx->gpr[3] = 0;    // still choosing
            return;
        }
        if (g_offersMore) {
            if (!FsBoardBrowser::CoversGameList()) FsPrompts::ShowThird(FsGameMenu::Words("Find a board", "Trouver un plateau", "Buscar tablero"));
            if (const uint32_t map = FsBoardBrowser::AtGameList(EasyRules(ctx), [&] { return InList(self); }); map != 0) {
                PutChosen(self, map);
                Call(ctx, FS_MapUpdateButtons, {self});
                Memory::Write32(self + kStep, kMoved);
            }
        }
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0187F70, FS_MapUpdateSelect, "FS_MapUpdateSelect");

// Game::MapIconButton::UpdateIcon: the picture comes with the original board's medal, which is not this board's.
extern "C" void FS_MapIconUpdate(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8021E6C8u);
    g_drawingIcon = IsCustom(Memory::Read32(ctx->gpr[3] + 0x188u));
    (*next)(ctx);
    g_drawingIcon = false;
}
REGISTER_NATIVE_WRAPPER_AS(0xF021E6C8, FS_MapIconUpdate, "FS_MapIconUpdate");

// Message::Manager::GetMessage(number), and the one that puts the text in a wide string.
extern "C" void FS_GetMessage(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8001C9C4u);
    const uint32_t message = ctx->gpr[4];
    if (const uint32_t text = FindMessage(message)) { ctx->gpr[3] = text; return; }
    (*next)(ctx);
    FsBoardNames::ChangeMessage(ctx, message);
}
REGISTER_NATIVE_WRAPPER_AS(0xF001C9C4, FS_GetMessage, "FS_GetMessage");

// This one looks the number up by itself. So the message joins the game's table for as long as that takes: at 4 is
// the number of buckets, at 8 the buckets, each the start of a list of {number, text, next}.
extern "C" void FS_GetWideMessage(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8001CB48u);
    const uint32_t manager = ctx->gpr[3], message = ctx->gpr[4];
    const uint32_t text = FindMessage(message);
    const uint32_t buckets = text != 0 && Memory::Read32(manager + 0xCu) != 0 ? Memory::Read32(manager + 4) : 0;
    if (buckets == 0) { (*next)(ctx); return; }
    const uint32_t bucket = Memory::Read32(manager + 8) + message % buckets * 4, first = Memory::Read32(bucket);
    Memory::Write32(kMessageNode, message);
    Memory::Write32(kMessageNode + 4, text);
    Memory::Write32(kMessageNode + 8, first);
    Memory::Write32(bucket, kMessageNode);
    (*next)(ctx);
    Memory::Write32(bucket, first);
}
REGISTER_NATIVE_WRAPPER_AS(0xF001CB48, FS_GetWideMessage, "FS_GetWideMessage");

// ---- what a board is ----

// A lookup whose first argument is the map number. For a custom board, `answer` gives the result. The translator
// reads the REGISTER lines from this file as text, so they can't be part of the macro.
#define FS_BOARD_LOOKUP(address, name, answer)                                                                  \
    extern "C" void name(CpuContext* ctx) {                                                                     \
        static const Entry next = NextTranslation(address);                                                     \
        const uint32_t id = ctx->gpr[3];                                                                        \
        if (const CustomBoard* board = Find(id)) { (void)board; ctx->gpr[3] = static_cast<uint32_t>(answer); }  \
        else if (id == kGetMore) ctx->gpr[3] = 0;                                                               \
        else (*next)(ctx);                                                                                      \
    }

// The same, where the answer is the stand-in's.
#define FS_BOARD_BORROWS(address, name)                                                                         \
    extern "C" void name(CpuContext* ctx) {                                                                     \
        static const Entry next = NextTranslation(address);                                                     \
        if (const CustomBoard* board = Find(ctx->gpr[3])) ctx->gpr[3] = board->standIn;                         \
        (*next)(ctx);                                                                                           \
    }

FS_BOARD_LOOKUP(0x801CC9E4u, FS_GetDesignType, board->settings.theme == boardfile::Theme::Mario ? 0 : 1)
REGISTER_NATIVE_WRAPPER_AS(0xF01CC9E4, FS_GetDesignType, "FS_GetDesignType");
FS_BOARD_LOOKUP(0x801CCA18u, FS_GetStageNameID, MessageId(id, Text::Name))
REGISTER_NATIVE_WRAPPER_AS(0xF01CCA18, FS_GetStageNameID, "FS_GetStageNameID");
FS_BOARD_LOOKUP(0x801CCA44u, FS_GetRuleFlag, board->settings.rules == boardfile::RuleSet::Easy ? 1 : 0)
REGISTER_NATIVE_WRAPPER_AS(0xF01CCA44, FS_GetRuleFlag, "FS_GetRuleFlag");
FS_BOARD_LOOKUP(0x801CCA5Cu, FS_GetMapFrbName, PutLayout(*board, id, ctx->gpr[4]))
REGISTER_NATIVE_WRAPPER_AS(0xF01CCA5C, FS_GetMapFrbName, "FS_GetMapFrbName");
FS_BOARD_LOOKUP(0x801CCA7Cu, FS_GetMapMapNum, std::min<size_t>(board->layouts.size(), kLayouts))
REGISTER_NATIVE_WRAPPER_AS(0xF01CCA7C, FS_GetMapMapNum, "FS_GetMapMapNum");
FS_BOARD_LOOKUP(0x80211B8Cu, FS_GetMapDefaultGoalMoney, board->settings.targetAmount)
REGISTER_NATIVE_WRAPPER_AS(0xF0211B8C, FS_GetMapDefaultGoalMoney, "FS_GetMapDefaultGoalMoney");
FS_BOARD_LOOKUP(0x80211C6Cu, FS_GetMapDefaultInitMoney, board->settings.initialCash)
REGISTER_NATIVE_WRAPPER_AS(0xF0211C6C, FS_GetMapDefaultInitMoney, "FS_GetMapDefaultInitMoney");
FS_BOARD_LOOKUP(0x80211FFCu, FS_GetMapClearRank, std::clamp(board->settings.tour.clearRank, 1, 4))
REGISTER_NATIVE_WRAPPER_AS(0xF0211FFC, FS_GetMapClearRank, "FS_GetMapClearRank");
FS_BOARD_LOOKUP(0x802120E8u, FS_GetMapInformationText, MessageId(id, Text::Description))
REGISTER_NATIVE_WRAPPER_AS(0xF02120E8, FS_GetMapInformationText, "FS_GetMapInformationText");
// What to do to unlock it. Only asked for the entry that is not a board.
extern "C" void FS_GetMapLockInfoText(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80212124u);
    if (ctx->gpr[3] == kGetMore) ctx->gpr[3] = MessageId(kGetMore, Text::Description);
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0212124, FS_GetMapLockInfoText, "FS_GetMapLockInfoText");
FS_BOARD_BORROWS(0x80211D50u, FS_GetMapDifficulty)
REGISTER_NATIVE_WRAPPER_AS(0xF0211D50, FS_GetMapDifficulty, "FS_GetMapDifficulty");
FS_BOARD_BORROWS(0x80211E34u, FS_GetMapGeneralPlayTime)
REGISTER_NATIVE_WRAPPER_AS(0xF0211E34, FS_GetMapGeneralPlayTime, "FS_GetMapGeneralPlayTime");
FS_BOARD_BORROWS(0x80211F18u, FS_GetMapDefaultHasanPlayer)
REGISTER_NATIVE_WRAPPER_AS(0xF0211F18, FS_GetMapDefaultHasanPlayer, "FS_GetMapDefaultHasanPlayer");
// The entry that is not a board has none of the 18 pictures, and no record in the 32 bits that hold them.
extern "C" void FS_GetMapOrigin(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8020CAC8u);
    if (const CustomBoard* board = Find(ctx->gpr[3])) ctx->gpr[3] = static_cast<uint32_t>(IconOf(*board));
    else if (ctx->gpr[3] == kGetMore) ctx->gpr[3] = 31;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF020CAC8, FS_GetMapOrigin, "FS_GetMapOrigin");
// The results screen saves the record under this number. It stays the custom board's, so the wrappers below see it.
FS_BOARD_LOOKUP(0x801CCB04u, FS_GetMapOriginID, id)
REGISTER_NATIVE_WRAPPER_AS(0xF01CCB04, FS_GetMapOriginID, "FS_GetMapOriginID");

// Game::GetMapResourceName: the name of the background's files. The same name picks the board's pictures in the list and
// on the screen where the turn order is drawn, which only the disc's backgrounds have.
bool g_drawingPictures = false;
extern "C" void FS_GetMapResourceName(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801CCA2Cu);
    if (const CustomBoard* board = Find(ctx->gpr[3])) {
        if (!g_drawingPictures && !BoardMedia::Background().empty()) {
            ctx->gpr[3] = PutText(BoardMedia::Background());
            return;
        }
        ctx->gpr[3] = board->standIn;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01CCA2C, FS_GetMapResourceName, "FS_GetMapResourceName");

// Game::GameTurnLot::Base_LoadRes and Game::TurnBGUI::SetStage, which draw those pictures.
#define FS_BOARD_PICTURES(address, name)                                                                        \
    extern "C" void name(CpuContext* ctx) {                                                                     \
        static const Entry next = NextTranslation(address);                                                     \
        g_drawingPictures = true;                                                                               \
        (*next)(ctx);                                                                                           \
        g_drawingPictures = false;                                                                              \
    }
FS_BOARD_PICTURES(0x80159B34u, FS_TurnLotLoadRes)
REGISTER_NATIVE_WRAPPER_AS(0xF0159B34, FS_TurnLotLoadRes, "FS_TurnLotLoadRes");
FS_BOARD_PICTURES(0x8018DCF8u, FS_TurnBackgroundSetStage)
REGISTER_NATIVE_WRAPPER_AS(0xF018DCF8, FS_TurnBackgroundSetStage, "FS_TurnBackgroundSetStage");

// Game::GetBGSequence: the Miis who play baseball in Mario Stadium. Its models are not in another background.
extern "C" void FS_GetBGSequence(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801CCB1Cu);
    if (const CustomBoard* board = Find(ctx->gpr[3])) {
        if (!BoardMedia::Background().empty()) { ctx->gpr[3] = 0; return; }
        ctx->gpr[3] = board->standIn;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01CCB1C, FS_GetBGSequence, "FS_GetBGSequence");

// Game::GetBGMID and what it ends with, Game::ConvBGMID(place in the table of music, -1).
extern "C" void FS_GetBGMID(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x801CC9FCu), convert = NextTranslation(0x801CC838u);
    const CustomBoard* board = Find(ctx->gpr[3]);
    if (const uint32_t own = board ? BoardMedia::MapMusic() : 0) { ctx->gpr[3] = own; return; }
    const int music = board ? MusicIndex(board->settings.bgmId) : -1;
    if (music >= 0) {
        ctx->gpr[3] = static_cast<uint32_t>(music);
        ctx->gpr[4] = static_cast<uint32_t>(-1);
        (*convert)(ctx);
        return;
    }
    if (board) ctx->gpr[3] = board->standIn;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01CC9FC, FS_GetBGMID, "FS_GetBGMID");

// Game::GameSequenceDataAdapter::GetMapOpponents(out, map)
extern "C" void FS_GetMapOpponents(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x80211A80u);
    if (const CustomBoard* board = Find(ctx->gpr[4])) ctx->gpr[4] = board->standIn;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0211A80, FS_GetMapOpponents, "FS_GetMapOpponents");

// Game::GetMapSwitchParam: the points around which the squares turn when a switch changes the layout, as a count
// and then x, height, y for each. 0 for none.
uint32_t SwitchTable(CpuContext* ctx, const CustomBoard& board, uint32_t id) {
    const auto& points = board.settings.switchRotationOrigins;
    uint32_t count = std::min<uint32_t>(static_cast<uint32_t>(points.size()), kMostSwitchPoints);
    if (count == 0) return 0;
    uint32_t table = kSwitchTables + id % kTables * kSwitchTableSize;
    if (count > kSwitchTablePoints) {
        static uint32_t large = 0;    // made once, and kept
        if (large == 0) large = FsGuest::New(ctx, 4 + kMostSwitchPoints * 12);
        if (large != 0) table = large;
        else count = kSwitchTablePoints;
    }
    Memory::Write32(table, count);
    for (uint32_t i = 0; i < count; ++i) {
        Memory::WriteFloat32(table + 4 + i * 12, static_cast<float>(points[i].x));
        Memory::WriteFloat32(table + 8 + i * 12, 0.0f);
        Memory::WriteFloat32(table + 12 + i * 12, static_cast<float>(points[i].y));
    }
    return table;
}
FS_BOARD_LOOKUP(0x801CCAD4u, FS_GetMapSwitchParam, SwitchTable(ctx, *board, id))
REGISTER_NATIVE_WRAPPER_AS(0xF01CCAD4, FS_GetMapSwitchParam, "FS_GetMapSwitchParam");

// Game::GetMapGalaxyParam: how a board that wraps around is curved. 0 for a flat one.
uint32_t LoopTable(const CustomBoard& board, uint32_t id) {
    const auto& looping = board.settings.looping;
    if (!looping || looping->mode == boardfile::LoopMode::None) return 0;
    const uint32_t table = kLoopTables + id % kTables * kLoopTableSize;
    Memory::WriteFloat32(table, static_cast<float>(looping->radius));
    Memory::WriteFloat32(table + 4, static_cast<float>(looping->horizontalPadding));
    Memory::WriteFloat32(table + 8, static_cast<float>(looping->verticalSquareCount));
    return table;
}
FS_BOARD_LOOKUP(0x801CCAECu, FS_GetMapGalaxyParam, LoopTable(*board, id))
REGISTER_NATIVE_WRAPPER_AS(0xF01CCAEC, FS_GetMapGalaxyParam, "FS_GetMapGalaxyParam");

// Game::uitext::get_area_name: the names of the districts, by the selected map. The practice boards have too few.
extern "C" void FS_GetAreaName(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x800F83D8u);
    if (FsBoardNames::GiveDistrictName(ctx)) return;
    const uint32_t info = SelectInfo(ctx), map = Memory::Read32(info + kSelectedMap);
    const CustomBoard* board = Find(map);
    if (board) Memory::Write32(info + kSelectedMap, board->standIn);
    (*next)(ctx);
    if (board) Memory::Write32(info + kSelectedMap, map);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F83D8, FS_GetAreaName, "FS_GetAreaName");

// ---- the match ----

// Before Game::GameManager's constructor, which loads the board. Its files are read again, for whoever just changed
// them.
void MatchStarting(CpuContext* ctx) {
    g_playing.reset();
    if (const char* folder = FsTestMode::LentBoard()) {
        uint32_t map = 0;
        const bool easy = Memory::Read8(SelectInfo(ctx) + kSelectedRules) != 0;
        const std::string problem = Lend(RuntimeConfigFile::PathFromUtf8(folder), easy, &map);
        RT_LOG(RT_TAG_RUNTIME) << "Lent board: " << map << " " << problem << std::endl;
        for (const BoardFile& file : FilesOf(map))
            RT_LOG(RT_TAG_RUNTIME) << "  " << RuntimeConfigFile::PathToUtf8(file.path.filename()) << " " << file.size << std::endl;
        if (map != 0) Memory::Write32(SelectInfo(ctx) + kSelectedMap, map);
    }
    if (CustomBoard* board = Find(Memory::Read32(SelectInfo(ctx) + kSelectedMap))) {
        CustomBoard fresh = *board;
        Read(fresh);
        if (fresh.problem.empty()) *board = std::move(fresh);    // otherwise as it was in the list
        g_playing = Playing{board->Media(), WithSafeNames(board->settings), board->layouts};
        RT_LOG(RT_TAG_RUNTIME) << "Match on custom board " << board->name << std::endl;
    }
    BoardMedia::MatchStarting(Current());
}

// The deck holds 64 cards. The game's table says how often each of the 128 is in it.
void WriteCardTable(const boardfile::BoardSettings& settings) {
    // Cards 1 to 128, lowest bit first.
    constexpr uint32_t kStandardCards[] = {0xF77F5FF7u, 0x5DF2A7EBu, 0x202BB5E4u, 0x0000000Au};
    constexpr uint32_t kEasyCards[] = {0x37EF6FFFu, 0x03E608C1u, 0x202BEFC1u, 0x003B0F2Au};
    const auto& defaults = settings.rules == boardfile::RuleSet::Easy ? kEasyCards : kStandardCards;
    std::array<bool, 128> cards{};
    if (settings.ventureCards) cards = *settings.ventureCards;
    if (settings.rules == boardfile::RuleSet::Easy)
        for (int card = 1; card <= 128; ++card)
            if (boardfile::cardNeedsDistricts(card)) cards[card - 1] = false;    // the game would stop on it
    uint32_t count = static_cast<uint32_t>(std::count(cards.begin(), cards.end(), true));
    if (count == 0) {
        for (uint32_t i = 0; i < 128; ++i) cards[i] = defaults[i / 32] >> i % 32 & 1;
        count = static_cast<uint32_t>(std::count(cards.begin(), cards.end(), true));
    }
    for (uint32_t i = 0, seen = 0; i < 0x82; ++i) {
        uint8_t copies = 0;
        if (i < 128 && cards[i]) copies = static_cast<uint8_t>(std::max(1u, 64 / count + (seen++ < 64 % count ? 1 : 0)));
        Memory::Write8(kCardTable + i, copies);
    }
}

// Gm::Board::Load(file, target, start, map, easy, bool). It only knows the venture cards of its own boards.
extern "C" void FS_BoardLoad(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8007E034u), initCards = NextTranslation(0x8009B84Cu);
    const uint32_t self = ctx->gpr[3];
    const CustomBoard* board = Find(ctx->gpr[7]);
    ctx->gpr[6] = FsMatchSetup::ReadyCash(ctx->gpr[6]);
    (*next)(ctx);
    if (!board) return;
    WriteCardTable(board->settings);
    Call(ctx, initCards, {self + 0x51A4u, 0, 0, kCardTable});
}
REGISTER_NATIVE_WRAPPER_AS(0xF007E034, FS_BoardLoad, "FS_BoardLoad");

// ---- records ----

FS_BOARD_LOOKUP(0x8020F8E8u, FS_SetMapReleased, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020F8E8, FS_SetMapReleased, "FS_SetMapReleased");
FS_BOARD_LOOKUP(0x8020F9C0u, FS_IsMapNew, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020F9C0, FS_IsMapNew, "FS_IsMapNew");
FS_BOARD_LOOKUP(0x8020FB3Cu, FS_SetMapNew, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020FB3C, FS_SetMapNew, "FS_SetMapNew");
FS_BOARD_LOOKUP(0x8020FCBCu, FS_IsMapNewFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020FCBC, FS_IsMapNewFirst, "FS_IsMapNewFirst");
FS_BOARD_LOOKUP(0x8020FE04u, FS_SetMapNewFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020FE04, FS_SetMapNewFirst, "FS_SetMapNewFirst");
FS_BOARD_LOOKUP(0x8020FEDCu, FS_IsMapClearFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020FEDC, FS_IsMapClearFirst, "FS_IsMapClearFirst");
FS_BOARD_LOOKUP(0x80210024u, FS_SetMapClearFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF0210024, FS_SetMapClearFirst, "FS_SetMapClearFirst");
FS_BOARD_LOOKUP(0x802100FCu, FS_IsMapVictoryFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF02100FC, FS_IsMapVictoryFirst, "FS_IsMapVictoryFirst");
FS_BOARD_LOOKUP(0x80210244u, FS_SetMapVictoryFirst, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF0210244, FS_SetMapVictoryFirst, "FS_SetMapVictoryFirst");
FS_BOARD_LOOKUP(0x802105ACu, FS_SetMapClearRank, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF02105AC, FS_SetMapClearRank, "FS_SetMapClearRank");
FS_BOARD_LOOKUP(0x80210820u, FS_IsMapVictory, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF0210820, FS_IsMapVictory, "FS_IsMapVictory");
FS_BOARD_LOOKUP(0x8020F630u, FS_IsLastStage, 0)
REGISTER_NATIVE_WRAPPER_AS(0xF020F630, FS_IsLastStage, "FS_IsLastStage");

extern "C" void FS_IsMapClear(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x802103B0u);
    if (g_drawingIcon || IsCustom(ctx->gpr[3]) || ctx->gpr[3] == kGetMore) ctx->gpr[3] = 0;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF02103B0, FS_IsMapClear, "FS_IsMapClear");

extern "C" void FS_GetMapRank(CpuContext* ctx) {
    static const Entry next = NextTranslation(0x8021067Cu);
    if (g_drawingIcon || IsCustom(ctx->gpr[3]) || ctx->gpr[3] == kGetMore) ctx->gpr[3] = static_cast<uint32_t>(-1);
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF021067C, FS_GetMapRank, "FS_GetMapRank");

// ---- quick saves ----

// Flag::SaveData::SetupSuspendData(user, slot, info)
extern "C" void FS_SetupSuspendData(CpuContext* ctx) {
    if (Replay::IsReplay()) return;    // it leaves the save alone
    FsDice::Suspended();
    if (SavedMatches::Save(ctx)) return;    // a match with friends
    static const Entry next = NextTranslation(0x80012B78u);
    const uint32_t suspend = SuspendAddress(ctx->gpr[3], ctx->gpr[4]);
    const CustomBoard* board = Find(Memory::Read32(ctx->gpr[5] + kSelectedMap));
    (*next)(ctx);
    if (!board) return;
    if (!BigSaves::Finish(ctx, suspend + kSuspendMatch, kSuspendMark - kSuspendMatch))
        return Memory::Write8(suspend + kSuspendMap, 0xFF);    // no quick save
    Memory::Write8(suspend + kSuspendMap, static_cast<uint8_t>(board->standIn));
    const auto mark = SuspendMark(HashMatch(suspend), *board);
    for (uint32_t i = 0; i < 4; ++i) Memory::Write32(suspend + kSuspendMark + i * 4, mark[i]);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0012B78, FS_SetupSuspendData, "FS_SetupSuspendData");

// Flag::SaveData::SuspendDate2GSI(user, slot, info)
extern "C" void FS_SuspendDataToInfo(CpuContext* ctx) {
    if (SavedMatches::ReadInfo(ctx)) return;    // a match with friends
    static const Entry next = NextTranslation(0x80012D44u);
    const uint32_t suspend = SuspendAddress(ctx->gpr[3], ctx->gpr[4]), info = ctx->gpr[5];
    (*next)(ctx);
    if (const Suspended found = FindSuspended(suspend); found.map != 0) Memory::Write32(info + kSelectedMap, found.map);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0012D44, FS_SuspendDataToInfo, "FS_SuspendDataToInfo");

// Flag::SaveData::IsSuspendData(user, slot). Without its board, a quick save can't go on. It comes back if the board
// does, unless another match is saved over it.
extern "C" void FS_IsSuspendData(CpuContext* ctx) {
    if (SavedMatches::IsThere(ctx)) return;    // a match with friends
    static const Entry next = NextTranslation(0x800135C4u);
    const uint32_t suspend = SuspendAddress(ctx->gpr[3], ctx->gpr[4]);
    (*next)(ctx);
    if (ctx->gpr[3] == 0) return;
    if (const Suspended found = FindSuspended(suspend); found.custom && found.map == 0) ctx->gpr[3] = 0;
}
REGISTER_NATIVE_WRAPPER_AS(0xF00135C4, FS_IsSuspendData, "FS_IsSuspendData");

// After Gm::Board::LoadGame(data), which brings back the number that the board had when it was saved.
void GameLoaded(CpuContext* ctx, uint32_t board) {
    const uint32_t map = Memory::Read32(SelectInfo(ctx) + kSelectedMap);
    if (IsCustom(map)) Memory::Write32(board + 0x53F0u, map);
}

} // namespace CustomBoards
