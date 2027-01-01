// Quick save for matches with friends. The original only has it for a match played alone: its save file has four
// places, for Standard and Easy Rules in Tour mode and Free Play. "Quick save" is left out of the menu when friends
// play, although what it saves (Gm::Board::SaveGame and the match settings) covers any players.
//
// So this puts "Quick save" back in that menu, and gives a match with friends a file of its own instead of a place in
// the save file. To the game such a file looks like the place for the same rules and mode: while one of its
// functions works on that place, the file's contents are there, and afterwards the player's own quick save is back.
// The question whether to go on with the saved match, and everything after it, is the game's own too.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include "fs_saved_matches.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include "abi_bridge.h"
#include "fs_big_saves.h"
#include "fs_guest.h"
#include "fs_match_state.h"
#include "fs_menu.h"
#include "fs_party.h"
#include "fs_replay.h"
#include "fs_test_play.h"
#include "fs_trades.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include <imgui.h>
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace fs = std::filesystem;

namespace SavedMatches {
namespace {
using FsGuest::Call;
using FsGuest::Stack;
using ::GuestFunctions::NextTranslation;

// Flag::SaveData: ten users with four quick saves each.
constexpr uint32_t kSaveData = 0x804AC788u, kUserSize = 0xE780u, kFirstPlace = 0x1E98u, kPlaceSize = 0x3240u;
constexpr uint32_t kUser = kSaveData + 4;    // whose profile is in use; -1 when friends play
constexpr uint32_t kUsers = 10, kPlaces = 4;

// Game::GAMESELECT_INFO: the match settings, with four players.
constexpr uint32_t kInfoSize = 0x250u, kInfoPlayers = 4, kInfoPlayerSize = 0x84u, kInfoResumed = 0x234u;

// Game::GameSequenceDataAdapter
constexpr uint32_t kPlayMode = 0x80817EB0u;    // 0: play alone
constexpr uint32_t kOnline = 0x80817EC4u;

struct File {
    fs::path path;
    uint32_t place = 0;
    std::vector<uint8_t> info, saved;    // the match settings, and the quick save
    std::vector<uint8_t> dice;           // fs_dice.cpp's file with the rolls so far; empty if there is none
};

std::optional<File> g_file;       // the saved match that was looked at last, and goes on if one does
uint32_t g_record = 0;            // where the game reads it; made once, and kept
bool g_inside = false;            // the game's own function is at work on the borrowed place

bool Friends() { return !g_inside && Memory::Read32(kPlayMode) != 0 && Memory::Read8(kOnline) == 0 && !FsTestPlay::Playing(); }
bool WithFriends() { return Friends() && !Replay::IsReplay(); }

std::vector<uint8_t> ReadGuest(uint32_t address, uint32_t size) {
    const uint8_t* bytes = Memory::GetPointer(address, size);
    return {bytes, bytes + size};
}
void WriteGuest(uint32_t address, const std::vector<uint8_t>& bytes) {
    std::memcpy(Memory::GetPointer(address, static_cast<uint32_t>(bytes.size())), bytes.data(), bytes.size());
}

// Puts a saved match in one of the save file's places for as long as this lives.
class Borrowed {
public:
    Borrowed(uint32_t user, uint32_t place, const std::vector<uint8_t>& contents)
        : at_(kSaveData + user * kUserSize + kFirstPlace + place * kPlaceSize), own_(ReadGuest(at_, kPlaceSize)) {
        WriteGuest(at_, contents);
        g_inside = true;
    }
    ~Borrowed() {
        g_inside = false;
        WriteGuest(at_, own_);
    }
    Borrowed(const Borrowed&) = delete;
    Borrowed& operator=(const Borrowed&) = delete;
    std::vector<uint8_t> Contents() const { return ReadGuest(at_, kPlaceSize); }

private:
    uint32_t at_;
    std::vector<uint8_t> own_;
};

uint32_t SomeUser(uint32_t user) { return user < kUsers ? user : 0; }

// ---- the files ----
// Big-endian numbers, like the game's own data inside: the magic, the version, the place, the sizes of the three
// parts, the parts, and a hash of everything before it.

constexpr char kMagic[8] = {'S', 'Y', 'M', 'A', 'T', 'C', 'H', '\n'};
constexpr uint32_t kVersion = 1, kHeaderSize = 8 + 5 * 4, kMostDice = 0x40000u;

uint32_t Hash(const uint8_t* bytes, size_t size) {    // FNV-1a
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}
void Put(std::vector<uint8_t>& out, uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<uint8_t>(value >> shift));
}
uint32_t Get(const std::vector<uint8_t>& bytes, size_t at) {
    return uint32_t{bytes[at]} << 24 | uint32_t{bytes[at + 1]} << 16 | uint32_t{bytes[at + 2]} << 8 | bytes[at + 3];
}

bool Write(const File& file) {
    std::vector<uint8_t> out(std::begin(kMagic), std::end(kMagic));
    Put(out, kVersion);
    Put(out, file.place);
    for (const auto* part : {&file.info, &file.saved, &file.dice}) Put(out, static_cast<uint32_t>(part->size()));
    for (const auto* part : {&file.info, &file.saved, &file.dice}) out.insert(out.end(), part->begin(), part->end());
    Put(out, Hash(out.data(), out.size()));
    std::error_code error;
    fs::create_directories(file.path.parent_path(), error);
    // First beside it, so that a full disk or a crash can't cost the file that is there.
    fs::path part = file.path;
    part += ".part";
    {
        std::ofstream stream(part, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        stream.close();
        if (!stream) return false;
    }
    fs::rename(part, file.path, error);
    return !error;
}

std::optional<File> Read(const fs::path& path) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    constexpr uint32_t kLeast = kHeaderSize + kInfoSize + kPlaceSize + 4;
    if (error || size < kLeast || size > kLeast + kMostDice) return {};
    std::ifstream stream(path, std::ios::binary);
    const std::vector<uint8_t> in{std::istreambuf_iterator<char>(stream), {}};
    if (in.size() != size || std::memcmp(in.data(), kMagic, sizeof kMagic) != 0 || Get(in, 8) != kVersion) return {};
    if (Get(in, in.size() - 4) != Hash(in.data(), in.size() - 4)) return {};
    File file{.path = path, .place = Get(in, 12), .info = {}, .saved = {}, .dice = {}};
    const uint32_t info = Get(in, 16), saved = Get(in, 20), dice = Get(in, 24);
    if (file.place >= kPlaces || info != kInfoSize || saved != kPlaceSize || dice != size - kLeast) return {};
    auto at = in.begin() + kHeaderSize;
    file.info.assign(at, at + info);
    file.saved.assign(at + info, at + info + saved);
    file.dice.assign(at + info + saved, at + info + saved + dice);
    return file;
}

// fs_dice.cpp keeps the rolls of one match in this file, and reads it when a saved match goes on. Another match may
// have been played since, so each saved match has its own copy.
fs::path DicePath() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "dice-of-last-match.txt"; }

std::vector<uint8_t> ReadDice() {
    std::ifstream stream(DicePath(), std::ios::binary);
    std::vector<uint8_t> dice{std::istreambuf_iterator<char>(stream), {}};
    if (dice.size() > kMostDice) dice.clear();
    return dice;
}
void RestoreDice(const std::vector<uint8_t>& dice) {
    if (dice.empty()) return;
    std::ofstream stream(DicePath(), std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(dice.data()), static_cast<std::streamsize>(dice.size()));
}

// The names start with the date, so the newest comes first.
std::vector<fs::path> Files() {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator it(Folder(), error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".match") found.push_back(it->path());
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.filename() > b.filename(); });
    return found;
}

fs::path NewPath() {
    const std::time_t now = std::time(nullptr);
    char name[32];
    std::strftime(name, sizeof name, "%Y-%m-%d %H.%M.%S", std::localtime(&now));
    fs::path path = Folder() / (std::string(name) + ".match");
    std::error_code error;
    for (int i = 2; fs::exists(path, error); ++i) path = Folder() / (std::string(name) + " " + std::to_string(i) + ".match");
    return path;
}

// The newest saved match for a place that can go on now. One whose custom board is gone can't.
bool Find(CpuContext* ctx, uint32_t user, uint32_t place) {
    for (const fs::path& path : Files()) {
        auto file = Read(path);
        if (!file) {
            RT_LOG(RT_TAG_RUNTIME) << "Saved matches: " << RuntimeConfigFile::PathToUtf8(path) << " is damaged or from another version" << std::endl;
            continue;
        }
        if (file->place != place) continue;
        const Borrowed borrowed(user, place, file->saved);
        const Stack stack(ctx);
        if (Call(ctx, 0x800135C4u, {user, place}) == 0) continue;
        g_file = std::move(file);
        return true;
    }
    g_file.reset();
    return false;
}

// Where the game can read the saved match.
uint32_t InMemory(CpuContext* ctx) {
    if (g_record == 0) g_record = FsGuest::New(ctx, kPlaceSize);
    if (g_record != 0) WriteGuest(g_record, g_file->saved);
    return g_record;
}

// Why the board of the saved match can't go on the one that is being played; empty if it can. The file may come from
// a stranger, and the game itself checks nothing.
constexpr uint32_t kState = 8;    // where Gm::Board::SaveGame's data begins in a quick save
std::string Problem(const File& file) {
    const auto match = BigSaves::Unpack({file.saved.begin() + kState, file.saved.end()});
    return match ? MatchState::Problem(*match) : "it is damaged";
}

// ---- the question whether to go on ----
//
// Played alone, Game::RestartCheckScene asks it between the main menu and the choice of players. Friends go from the
// rules straight to the number of players, so it comes in between those two.

constexpr uint32_t kRules = 4, kMainMenu = 12, kGoOn = 27, kCharacters = 30, kPeople = 33;    // the screens' numbers
constexpr uint32_t kScene = 0x2A8;    // in Game::GameSequenceManager
std::vector<uint8_t> g_before;        // the settings before the saved match's replace them
} // namespace

fs::path Folder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "saved-matches"; }

bool Save(CpuContext* ctx) {
    if (!WithFriends()) return false;
    const uint32_t user = SomeUser(ctx->gpr[3]), place = ctx->gpr[4], info = ctx->gpr[5];
    if (place >= kPlaces) return false;
    File file{.path = {}, .place = place, .info = ReadGuest(info, kInfoSize), .saved = {}, .dice = ReadDice()};
    {
        const Borrowed borrowed(user, place, std::vector<uint8_t>(kPlaceSize, 0));
        const Stack stack(ctx);
        Call(ctx, 0x80012B78u, {user, place, info});
        file.saved = borrowed.Contents();
    }
    // A match that went on from a file goes back to that file.
    const bool again = Memory::Read32(info + kInfoResumed) != 0 && g_file && g_file->place == place;
    file.path = again ? g_file->path : NewPath();
    const bool written = Write(file);
    RT_LOG(RT_TAG_RUNTIME) << "Saved matches: " << (written ? "saved " : "could not save ") << RuntimeConfigFile::PathToUtf8(file.path) << std::endl;
    if (written) {
        g_file = std::move(file);
    } else {
        FsMenu::OpenWindow("Quick save", [] {
            const std::string folder = RuntimeConfigFile::PathToUtf8(Folder());
            ImGui::TextWrapped("The match could not be saved. Check that this folder can be written to and that the disk is not full:");
            ImGui::TextWrapped("%s", folder.c_str());
        });
    }
    return true;
}

bool IsThere(CpuContext* ctx) {
    if (!WithFriends()) return false;
    const uint32_t user = SomeUser(ctx->gpr[3]), place = ctx->gpr[4];
    ctx->gpr[3] = place < kPlaces && Find(ctx, user, place) ? 1 : 0;
    return true;
}

bool ReadInfo(CpuContext* ctx) {
    if (!WithFriends()) return false;
    const uint32_t user = SomeUser(ctx->gpr[3]), place = ctx->gpr[4], info = ctx->gpr[5];
    if (place >= kPlaces || !Find(ctx, user, place)) return false;
    uint32_t answer;
    {
        const Borrowed borrowed(user, place, g_file->saved);
        const Stack stack(ctx);
        answer = Call(ctx, 0x80012D44u, {user, place, info});
    }
    uint32_t people = 0;
    for (uint32_t i = 0; i < kInfoPlayers; ++i) {
        const uint32_t player = info + 4 + i * kInfoPlayerSize;
        if (Memory::Read8(player) != 0 && Memory::Read32(player + 0x58) == 0) ++people;
    }
    const Stack stack(ctx);
    Call(ctx, 0x8020CD0Cu, {people});    // GameSequenceDataAdapter::SetNumHumanPlayer
    ctx->gpr[3] = answer;
    return true;
}

void NextScene(CpuContext* ctx) {
    if (!WithFriends()) return;
    const uint32_t manager = ctx->gpr[3], from = Memory::Read32(manager + kScene), to = ctx->gpr[4], forward = ctx->gpr[5];
    const Stack stack(ctx);
    uint32_t instead = to;
    if (from == kRules && to == kPeople) {
        if (Call(ctx, 0x8021230Cu, {2, 3}) != 0) {    // IsSuspendDataEnable, for these rules and this mode
            g_before = ReadGuest(Call(ctx, 0x800114A4u, {}), kInfoSize);    // Flag::Volatile::GetGameSelectInfoAccess
            instead = kGoOn;
        }
    } else if (from == kGoOn && (to == kCharacters || to == kMainMenu)) {    // a new match, or back
        if (!g_before.empty()) WriteGuest(Call(ctx, 0x800114A4u, {}), g_before);
        instead = to == kCharacters ? kPeople : kRules;
    }
    ctx->gpr[3] = manager;
    ctx->gpr[4] = instead;
    ctx->gpr[5] = forward;
}
} // namespace SavedMatches

using namespace SavedMatches;

// Game::GameManager::GetSuspendDataIdx(): 4 for a match with friends, which is no place at all. Here it is the place
// that the same match would have if it was played alone.
extern "C" void FS_SavedMatchPlace(CpuContext* ctx) {
    static const auto next = NextTranslation(0x800D2938u);
    const uint32_t mode = Memory::Read32(kPlayMode);
    const bool friends = WithFriends();
    if (friends) Memory::Write32(kPlayMode, 0);
    (*next)(ctx);
    if (friends) Memory::Write32(kPlayMode, mode);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00D2938, FS_SavedMatchPlace, "FS_SavedMatchPlace");

// Flag::SaveData::GetSuspendData(user, place): a new match reads Gm::Board::SaveGame's data from it.
extern "C" void FS_SavedMatchData(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80012B28u);
    const uint32_t at = WithFriends() && g_file ? InMemory(ctx) : 0;
    if (at != 0) {
        const std::string problem = Problem(*g_file);
        if (problem.empty()) {
            RestoreDice(g_file->dice);
        } else {
            // Without its first number Gm::Board::LoadGame leaves the board alone, so a new match begins.
            RT_LOG(RT_TAG_RUNTIME) << "Saved matches: can't go on with " << RuntimeConfigFile::PathToUtf8(g_file->path) << ": " << problem << std::endl;
            Memory::Write32(at + kState, 0);
            g_file.reset();
        }
        ctx->gpr[3] = at;
    } else {
        (*next)(ctx);
    }
}
REGISTER_NATIVE_WRAPPER_AS(0xF0012B28, FS_SavedMatchData, "FS_SavedMatchData");

// Flag::SaveData::GetSuspendDataRef(user, place): the menus read its date and turn.
extern "C" void FS_SavedMatchRecord(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80012B50u);
    const uint32_t at = WithFriends() && g_file ? InMemory(ctx) : 0;
    if (at != 0) ctx->gpr[3] = at;
    else (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0012B50, FS_SavedMatchRecord, "FS_SavedMatchRecord");

// Flag::SaveData::RestoreSuspendSetting(place): the results screen takes one setting from the quick save, as it opens
// after a match that was resumed. That match was played to its end, so its file goes. Until then it stays: a match that
// is left or stops halfway can start again from where it was saved.
extern "C" void FS_SavedMatchSetting(CpuContext* ctx) {
    static const auto next = NextTranslation(0x800132C4u);
    const uint32_t place = ctx->gpr[3], user = Memory::Read32(kUser);
    if (!WithFriends() || !g_file || place >= kPlaces) {
        (*next)(ctx);
        return;
    }
    const Borrowed borrowed(SomeUser(user), place, g_file->saved);
    Memory::Write32(kUser, SomeUser(user));
    (*next)(ctx);
    Memory::Write32(kUser, user);
    std::error_code error;
    fs::remove(g_file->path, error);
    RT_LOG(RT_TAG_RUNTIME) << "Saved matches: finished " << RuntimeConfigFile::PathToUtf8(g_file->path) << std::endl;
    g_file.reset();
}
REGISTER_NATIVE_WRAPPER_AS(0xF00132C4, FS_SavedMatchSetting, "FS_SavedMatchSetting");

// Game::GPProcContinueMenu::Proc(GameProgress*, GameInputBase*): the "Quick save" menu entry. Afterwards the game goes
// to the main menu, which is for a player with a profile. Friends go to the title screen, as after a whole match.
extern "C" void FS_QuickSaveEntry(CpuContext* ctx) {
    static const auto next = NextTranslation(0x801D2748u);
    (*next)(ctx);
    constexpr uint32_t kManager = 0x8081774Cu, kExit = 0x4A4u, kToMainMenu = 3, kToTitle = 4;
    const uint32_t manager = Memory::Read32(kManager);
    if (manager != 0 && WithFriends() && Memory::Read32(manager + kExit) == kToMainMenu) Memory::Write32(manager + kExit, kToTitle);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01D2748, FS_QuickSaveEntry, "FS_QuickSaveEntry");

// Flag::SaveData::ClearSuspendData(user, place): a match played alone is over. Friends have no place to clear.
extern "C" void FS_ClearQuickSave(CpuContext* ctx) {
    static const auto next = NextTranslation(0x80013598u);
    if (!WithFriends()) (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0013598, FS_ClearQuickSave, "FS_ClearQuickSave");

// ---- "Quick save" in the menu of a match with friends ----

namespace {
constexpr uint32_t kQuickSave = 5, kQuit = 6;    // what the entries of that menu do
constexpr uint32_t kQuickSaveText = 0xB7C;
bool g_openingMenu = false;
} // namespace

// The game leaves "Quick save" out of this menu when friends play. The same goes for a replay that the players took over.
// While it plays itself the menu stays as it was recorded.
namespace {
std::optional<uint32_t> g_playMode;
}

// fs_seats.cpp has the wrappers of the menu and its window, because "Concede" goes in there too.
bool SavedMatches::OtherMenuOpens(CpuContext* ctx) {
    MatchState::Test(ctx);
    if (Replay::IsReplay() && !Replay::Playing()) {
        g_playMode = Memory::Read32(kPlayMode);
        Memory::Write32(kPlayMode, 1);
    }
    return g_openingMenu = Replay::Playing() ? Friends() : WithFriends();
}
void SavedMatches::OtherMenuIsOpen() {
    g_openingMenu = false;
    if (g_playMode) Memory::Write32(kPlayMode, *g_playMode);
    g_playMode.reset();
}

// Game::MenuWindowUI::SetSelector(row, what it does, text, on)
extern "C" void FS_SetMenuEntry(CpuContext* ctx) {
    static const auto game = NextTranslation(0x801ECA90u);
    const auto next = [](CpuContext* now) {
        FsParty::MenuGetsLine(now);
        (*game)(now);
    };
    if (!FsTrades::KeepRow(static_cast<int32_t>(ctx->gpr[5]), ctx->gpr[4])) return;    // the limit on trade offers
    if (!g_openingMenu || ctx->gpr[5] != kQuit) {
        next(ctx);
        return;
    }
    const uint32_t window = ctx->gpr[3], row = ctx->gpr[4], text = ctx->gpr[6];
    {
        const Stack stack(ctx, 0x40);
        const uint32_t label = stack.at(0), about = stack.at(12);
        for (uint32_t i = 0; i < 0x28; i += 4) Memory::Write32(about + i, 0xFFFFFFFFu);
        Call(ctx, 0x800F7888u, {label, kQuickSaveText, about, 0, 0, 0});    // Game::uitext::get_string
        ctx->gpr[3] = window;
        ctx->gpr[4] = row;
        ctx->gpr[5] = kQuickSave;
        ctx->gpr[6] = label;
        ctx->gpr[7] = 1;
        next(ctx);
        if ((Memory::Read32(label) >> 31) != 0) FsGuest::Delete(ctx, Memory::Read32(label + 8));
    }
    ctx->gpr[3] = window;
    ctx->gpr[4] = row + 1;
    ctx->gpr[5] = kQuit;
    ctx->gpr[6] = text;
    ctx->gpr[7] = 1;
    next(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF01ECA90, FS_SetMenuEntry, "FS_SetMenuEntry");
