// A stand-in for the game around the real fs_party.cpp, fs_audience.cpp and the sandbox for mods, so that real phone pages can play with it through a real room
// server. It has just enough of the game's memory for a match that asks questions. phone_teams.mjs tells it what to do,
// a line at a time on the standard input, and reads what came of it from the standard output:
//   match                         a match begins; player n has controller n, all from 0
//   turn NUMBER PLAYER            that player's turn begins
//   mod FILE, mods off            runs one of the examples in libs/scripting, before the match; no mods any more
//   cash, card PLAYER, out PLAYER everybody's cash; takes the card that a mod gave a player; a player is out of the match
//   save, load                    keeps the match in a quick save, and goes on from there in a new match
//   guest, arrived A B C D        an online match in which another PC counts the votes, and that count
//   ask PLAYER TEXT|LINE|LINE     the game's own menu waits for that player
//   other PLAYER                  the menu "Other" of a turn, with the lines that leave the match
//   number PLAYER MOST            an amount from 0 to MOST is asked for
//   buttons PLACE                 the buttons that its phones press now
//   name PLAYER, places           what the game calls a player, and who has which place
//   remove PLACE, leave           the host removes a place's phones; the match ends
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "abi_bridge.h"
#include "fs_audience.h"
#include "fs_game_menu.h"
#include "fs_guest.h"
#include "fs_input.h"
#include "fs_match_log.h"
#include "fs_mod_cards.h"
#include "fs_mod_events.h"
#include "fs_mod_memory.h"
#include "fs_mods.h"
#include "fs_mods_shared.h"
#include "fs_online.h"
#include "fs_online_match.h"
#include "fs_online_room.h"
#include "fs_online_timer.h"
#include "fs_party.h"
#include "fs_party_join.h"
#include "fs_party_setup.h"
#include "fs_player_list.h"
#include "fs_privacy.h"
#include "fs_seats.h"
#include "fs_replay.h"
#include "guest_function_imports.h"
#include "netplay/client.h"

// ---- the game's memory, a byte at a time ----

static std::unordered_map<uint32_t, uint8_t> g_memory;
namespace RecompMod { std::atomic<uint8_t> g_executableWriteGuardPages[kExecutableWriteGuardPageCount]{}; }
namespace MemoryInline {
PageEntry g_pageTable[kPageCount]{};
uintptr_t g_fullReadablePageBias[kPageCount]{};
uintptr_t g_fullWritablePageBias[kPageCount]{};
const SparseWritablePageTable* g_sparseWritablePageTables[kPageCount]{};
uint8_t Read8Slow(uint32_t at) { const auto found = g_memory.find(at); return found == g_memory.end() ? 0 : found->second; }
uint16_t Read16Slow(uint32_t at) { return static_cast<uint16_t>(Read8Slow(at) << 8 | Read8Slow(at + 1)); }
uint32_t Read32Slow(uint32_t at) { return static_cast<uint32_t>(Read16Slow(at)) << 16 | Read16Slow(at + 2); }
void Write8Slow(uint32_t at, uint8_t value) { g_memory[at] = value; }
void Write16Slow(uint32_t at, uint16_t value) { Write8Slow(at, static_cast<uint8_t>(value >> 8)); Write8Slow(at + 1, static_cast<uint8_t>(value)); }
void Write32Slow(uint32_t at, uint32_t value) { Write16Slow(at, static_cast<uint16_t>(value >> 16)); Write16Slow(at + 2, static_cast<uint16_t>(value)); }
} // namespace MemoryInline
extern "C" const uint8_t kMkwGuestRegion = 0;
namespace GuestRegion { void FatalUnknownAddress(uint32_t) noexcept { std::abort(); } }
namespace RuntimeCrash { void FatalMissingGuestTarget(uint32_t target, CpuContext*) noexcept { std::fprintf(stderr, "no function %08x\n", target); std::abort(); } }

static CpuContext g_context{};
CpuContext& GetPersistentCpuContext() { return g_context; }
uint32_t FilterScnRendererPathMaskOption(uint32_t mask) noexcept { return mask; }

// ---- the functions of the game that take an answer ----

static bool g_waits = false, g_typing = false;
static void Say(const std::string& text) { std::cout << text << std::endl; }
static void Ok(CpuContext* ctx) {
    g_waits = false;
    int amount = 0;
    if (g_typing) for (uint32_t i = 8; i-- > 0;) amount = amount * 10 + Memory::Read8(0x90005068u + i);
    Say("ok " + std::to_string(g_typing ? amount : static_cast<int>(ctx->gpr[4])));
}
// SetProcSelect on an amount: moves the cursor, then turns the digit there.
static void Turn(CpuContext* ctx) {
    constexpr uint32_t kCursor = 0x90005058, kDigits = 0x90005068;
    const uint32_t cursor = Memory::Read32(kCursor) + ctx->gpr[4];
    Memory::Write32(kCursor, cursor);
    Memory::Write8(kDigits + cursor, static_cast<uint8_t>(Memory::Read8(kDigits + cursor) + ctx->gpr[5]));
}
static void Cancel(CpuContext*) { g_waits = false; Say("back"); }
void TranslatedFunctionRegistry::Register(TranslatedFunctionInfo) {}
const TranslatedFunctionInfo* TranslatedFunctionRegistry::FindByAddressPtrSlow(uint32_t address) {
    static const TranslatedFunctionInfo ok{.address = 0x80096F10, .rawCpuInvoker = Ok}, cancel{.address = 0x80096F90, .rawCpuInvoker = Cancel}, turn{.address = 0x80096E88, .rawCpuInvoker = Turn};
    return address == ok.address ? &ok : address == cancel.address ? &cancel : address == turn.address ? &turn : nullptr;
}
MKW_TRANSLATED_BODY_CALL static void Saved(CpuContext* ctx) { ctx->gpr[3] = 0x5000; }    // Gm::Board::SaveGame gives the size
namespace GuestFunctions { Entry NextTranslation(uint32_t) { return Saved; } }

// ---- the rest of Suit Yourself ----

static std::string g_server;
namespace FsGameMenu { std::string Words(const char* english, const char*, const char*) { return english; } void Refresh() {} }
namespace FsInput { bool TakePhoneCode() { return false; } }
namespace FsSeats { Plays Who(int) { return Plays::Person; } bool TimeIsUp(int) { return false; } bool TakeBack(int) { return false; } }
namespace FsPrivacy { bool Accepted() { return true; } void DrawAgreement() {} }
namespace FsPlayerList { void Rename(CpuContext*, int, const std::string&) {} }
static bool g_guest = false;
static std::optional<FsAudience::Votes> g_arrived;
namespace OnlineMatch {
bool Playing() { return g_guest; }
bool CountsAudience() { return false; }
void SendAudienceVotes(uint32_t, const FsAudience::Votes&) {}
std::optional<FsAudience::Votes> AudienceVotes(uint32_t) { return g_arrived; }
} // namespace OnlineMatch
namespace OnlineRoom { void Tell(std::string news, const char* tag) { Say("news " + std::string(tag) + ": " + news); } }
namespace Replay {
bool Playing() { return false; }
std::optional<FsAudience::Votes> AudienceVotes(uint32_t) { return {}; }
} // namespace Replay
namespace MatchLog {
Step::Step(const char* event, std::initializer_list<Fact> facts) : event_(event), facts_(facts), counted_(false) {}
Step::~Step() {
    std::string line = std::string("log ") + event_;
    for (const auto& [name, value] : facts_) line += ' ' + std::to_string(value);
    Say(line);
}
} // namespace MatchLog
namespace FsModCards {
bool Works(int) { return true; }
void AddCash(int player, int32_t amount) { const uint32_t at = FsMods::PlayerAddress(player) + 0x408; Memory::Write32(at, Memory::Read32(at) + static_cast<uint32_t>(amount)); }
void ShowCash(CpuContext*) {}
} // namespace FsModCards

// A match as scripts see it, with the same memory as in the game.
struct Seen : scripting::GameView {
    static bool In(int player) { return Memory::Read8(FsMods::PlayerAddress(player) + 0x470) != 0; }
    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (name == "cash") return *out = static_cast<double>(static_cast<int32_t>(Memory::Read32(FsMods::PlayerAddress(player) + 0x408))), true;
        if (name == "playing") return *out = In(player), true;
        return false;
    }
    bool playing() override { return FsModMemory::Playing(); }
    bool matchField(const std::string& name, scripting::Field* out) override {
        std::vector<scripting::Player> players;
        for (int i = 0; i < 4; ++i) if (In(i)) players.push_back({i});
        return name == "players" && (*out = players, true);
    }
    std::optional<uint64_t> chance(const scripting::Arguments&) override { return FsModMemory::Chance(); }
    std::optional<int32_t> recall(uint32_t key) override { return FsModMemory::Recall(key); }
    bool remember(uint32_t key, std::optional<int32_t> value) override { return !FsAudience::Reserved(key) && FsModMemory::Remember(key, value); }
    bool addCash(int player, int32_t amount) override { return FsModCards::AddCash(player, amount), true; }
    bool ask(const scripting::Question& question) override { return FsAudience::Ask(question); }
    bool giveCard(int player, int card) override { return FsAudience::GiveCard(player, card); }
};
static Seen g_seen;
static std::unique_ptr<scripting::Host> g_host;
namespace FsMods {
scripting::Host* RunningMods() { return g_host.get(); }
bool AnyScripts() { return g_host != nullptr; }
scripting::Host* Listeners(const char* event) { return g_host && g_host->handles(event) ? g_host.get() : nullptr; }
void WriteLog() {
    static std::size_t logged = 0;
    for (; g_host && logged < g_host->log().size(); ++logged) Say("mods " + g_host->log()[logged]);
}
} // namespace FsMods
extern "C" void FS_SaveGame(CpuContext* ctx);
static void RunMod(const std::string& file) {
    std::ifstream in(file.starts_with('/') ? file : SCRIPTS + file);
    g_host = std::make_unique<scripting::Host>(g_seen, std::vector<std::string>{"turn_begins", "audience_chose"});
    g_host->letRemember({FsMods::kModMemoryEvents.begin(), FsMods::kModMemoryEvents.end()});
    g_host->load(file, {std::istreambuf_iterator<char>(in), {}});
    FsMods::WriteLog();
}
namespace OnlineTimer { std::optional<Clock> Now() { return {}; } }
namespace FsPartyJoin {
bool WithFriends() { return true; }
bool Holds(int) { return false; }
std::array<bool, 4> Here() { return {}; }
void Free(int) {}
} // namespace FsPartyJoin
namespace FsPartySetup {
Stage Now() { return Stage::None; }
void EveryFrame(CpuContext*, const Players&) {}
std::string Describe(int, bool, const Players&) { return ""; }
const std::vector<std::string>& CustomBoardNames(int* version) { static const std::vector<std::string> none; *version = 0; return none; }
void Begin() {}
void Set(const std::string&, int) {}
bool Playable(int) { return true; }
void Start() {}
bool PressesA() { return false; }
} // namespace FsPartySetup
namespace FsOnline {
std::string Connect() { return g_server; }
std::string Server() { return g_server; }
uint32_t Build() { return 1; }
netplay::ClientConfig ClientSettings() { return {}; }
std::string Describe(netplay::ErrorCode) { return "no connection."; }
} // namespace FsOnline
namespace MatchLog {
std::string PlayerName(int player) {
    std::string name;
    for (uint32_t at = 0x90000218u + static_cast<uint32_t>(player) * 0x84 + 4; Memory::Read16(at) != 0; at += 2) name += static_cast<char>(Memory::Read16(at));
    return name;
}
std::string NameOfSquare(int square) { return "Square " + std::to_string(square); }
std::string NameOfDistrict(int district) { return "District " + std::to_string(district); }
std::string NameOfType(int type) { return "Type " + std::to_string(type); }
} // namespace MatchLog
namespace FsParty {
const std::vector<std::string>& Art() { static const std::vector<std::string> none; return none; }
std::string ArtOfSquare(int) { return {}; }
bool ShowsCode() { return false; }
void ShowCode(bool) {}
void ShowLine(const std::string& who, const std::string& what, int player) { Say("line " + std::to_string(player) + ' ' + who + ": " + what); }
} // namespace FsParty

namespace {

constexpr uint32_t kSettings = 0x90000000, kProgress = 0x90001000, kUi = 0x90002000, kTable = 0x90002100, kInput = 0x90002200, kMenu = 0x90003000, kNumber = 0x90005000;
constexpr uint32_t kTexts = 0x90010000, kUiNumber = 0x90002300, kTableNumber = 0x90002400;

uint32_t Text(uint32_t at, const std::string& text) {    // one of the game's std::strings
    Memory::Write32(at, 0x80000000u);
    Memory::Write32(at + 4, static_cast<uint32_t>(text.size()));
    Memory::Write32(at + 8, at + 12);
    FsGuest::WriteText(at + 12, text);
    return at;
}

void Begin() {
    Memory::Write32(0x8081727Cu, kSettings);
    Memory::Write32(0x80817708u, kProgress);
    Memory::Write32(FsGuest::kPlaceNum, 1);
    Memory::Write32(kProgress + 0x38, 2);    // the order of play is drawn
    Memory::Write8(FsGuest::kPlaces + FsGuest::kPlaceType, 1);
    for (uint32_t player = 0; player < 4; ++player) {
        const uint32_t info = kSettings + 0x218u + player * 0x84u;
        Memory::Write32(info + 0x60, player);
        const std::string name = std::string("Yoshi") + static_cast<char>('1' + player);
        for (uint32_t i = 0; i <= name.size(); ++i) Memory::Write16(info + 4 + i * 2, i < name.size() ? static_cast<uint8_t>(name[i]) : 0);
    }
    Memory::Write32(kInput, 0x80453C18u);    // vtable of Game::GameInputHuman
    for (int player = 0; player < 4; ++player) Memory::Write8(FsMods::PlayerAddress(player) + 0x470, 1);
    FsModMemory::MatchStarting();
}

void Ask(CpuContext* ctx, int player, const std::string& words) {
    std::vector<std::string> parts;
    std::istringstream in(words);
    for (std::string part; std::getline(in, part, '|');) parts.push_back(part);
    Memory::Write32(kUi, kTable);
    Memory::Write32(kTable + 0x10, 0x801EBC6Cu);    // Game::MenuWindowUI's procVirtualKey
    Memory::Write32(kUi + 4, kInput);
    Memory::Write32(kUi + 0x40, kMenu);
    Memory::Write32(kInput + 0x2C, static_cast<uint32_t>(player));
    ctx->gpr[3] = kMenu;
    ctx->gpr[6] = Text(kTexts, "");
    ctx->gpr[7] = Text(kTexts + 0x1000, parts.at(0));
    FsParty::MenuOpens(ctx);
    Memory::Write32(kMenu + 0x178, static_cast<uint32_t>(parts.size() - 1));
    for (uint32_t i = 1; i < parts.size(); ++i) {
        Memory::Write8(kMenu + 0x118 + i - 1, 1);
        Memory::Write32(kMenu + 0x124 + (i - 1) * 4, i - 1);
        ctx->gpr[3] = kMenu;
        ctx->gpr[4] = i - 1;
        ctx->gpr[6] = Text(kTexts + 0x2000, parts[i]);
        FsParty::MenuGetsLine(ctx);
    }
    g_waits = true;
    g_typing = false;
}

void Number(CpuContext* ctx, int player, int most) {
    Ask(ctx, player, "How many?");
    Memory::Write32(kTable + 0x10, 0x80115208u);    // the stockbroker's, which has the OK for the amount
    Memory::Write32(kUiNumber, kTableNumber);
    Memory::Write32(kTableNumber + 0x10, 0x80104C10u);
    Memory::Write32(kUiNumber + 4, kInput);
    Memory::Write32(kUiNumber + 0x40, kNumber);
    Memory::Write32(kNumber + 0x5C, 8);
    Memory::Write32(kNumber + 0x60, static_cast<uint32_t>(most));
    g_typing = true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_server = argv[1];
    setenv("FS_TEST_PARTY", "1", 1);

    CpuContext* ctx = &g_context;
    ctx->gpr[1] = 0x90100000;
    std::mutex lock;
    std::vector<std::string> said;
    std::atomic<bool> over{false};
    std::thread reader([&] {
        for (std::string line; std::getline(std::cin, line);) {
            const std::lock_guard guard(lock);
            said.push_back(line);
        }
        over = true;
    });
    std::string code;
    while (!over) {
        FsParty::EveryFrame(ctx);
        if (const std::string now = FsParty::Look().code; now != code) Say("room " + (code = now));
        std::vector<std::string> lines;
        {
            const std::lock_guard guard(lock);
            lines.swap(said);
        }
        for (const std::string& line : lines) {
            std::istringstream in(line);
            std::string what;
            int a = 0, b = 0;
            in >> what >> a >> b;
            if (what == "match") Begin();
            if (what == "turn") {
                Memory::Write32(kProgress + 0x38, 4);
                Memory::Write32(FsGuest::kBoard + 0x53FC, static_cast<uint32_t>(a));
                Memory::Write32(FsGuest::kCurrentPlayer, static_cast<uint32_t>(b));
                FsModMemory::TurnBegins();
            }
            if (what == "ask") Ask(ctx, a, line.substr(line.find(' ', 4) + 1));
            if (what == "other") {
                Ask(ctx, a, "Choose|Out for lunch|Quick save|Quit|Concede");
                Memory::Write32(kProgress + 0x38, 0x5F);
                for (uint32_t i = 0; i < 4; ++i) Memory::Write32(kMenu + 0x124 + i * 4, std::array<uint32_t, 4>{0, 5, 6, 0x100}[i]);
            }
            if (what == "buttons") Say("buttons " + std::to_string(FsParty::Buttons(a)));
            if (what == "number") Number(ctx, a, b);
            if (what == "leave") Memory::Write32(0x80817708u, 0), g_waits = false;
            if (what == "remove") FsParty::RemovePhone(a);
            if (what == "places") {
                std::string text = "places";
                for (const auto& place : FsParty::Look().places) text += ' ' + (place.taken ? place.name : "-") + '/' + std::to_string(place.phones) + (place.away ? "/away" : "");
                Say(text);
            }
            if (what == "mod") RunMod(line.substr(4));
            if (what == "mods") g_host.reset();
            if (what == "cash") {
                std::string text = "cash";
                for (int player = 0; player < 4; ++player) text += ' ' + std::to_string(Memory::Read32(FsMods::PlayerAddress(player) + 0x408));
                Say(text);
            }
            if (what == "card") Say("card " + std::to_string(FsAudience::TakeCard(a)));
            if (what == "out") Memory::Write8(FsMods::PlayerAddress(a) + 0x470, 0);
            if (what == "guest") g_guest = true;
            if (what == "arrived") {
                FsAudience::Votes votes{static_cast<uint16_t>(a), static_cast<uint16_t>(b)};
                in >> votes[2] >> votes[3];
                g_arrived = votes;
            }
            if (what == "save") {
                ctx->gpr[3] = FsMods::kBoard;
                ctx->gpr[4] = 0x90200000;
                FS_SaveGame(ctx);
            }
            if (what == "load") {
                FsModMemory::MatchEnding();
                FsModMemory::MatchStarting();
                FsModMemory::Loading();
                FsModMemory::Loaded(0x90200000);
            }
            if (what == "name") Say("name " + MatchLog::PlayerName(a) + ' ' + std::to_string(FsParty::PhonesOf(a)));
        }
        if (FsModMemory::InMatch() && (!OnlineMatch::Playing() || FsAudience::Ready())) FsAudience::BeforeStep(ctx);    // a step of the match
        if (g_waits) {
            if (g_typing) FsParty::Answer(ctx, kUiNumber);
            FsParty::Answer(ctx, kUi);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    reader.join();
    return 0;
}
