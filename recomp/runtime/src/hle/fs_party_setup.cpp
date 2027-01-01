// The match that is set up on a phone; see fs_party_setup.h and recomp/docs/party-mode.md.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include "fs_party_setup.h"

#include <algorithm>
#include <random>
#include <utility>
#include <string_view>
#include <vector>

#include "custom_boards.h"
#include "fs_downloads.h"
#include "fs_guest.h"
#include "fs_match_log.h"
#include "fs_party_join.h"
#include "memory.h"
#include "party/message.h"
#include "runtime_log.h"

namespace FsPartySetup {
namespace {

using FsGuest::Call;

// Game::GameSequenceManager, while the menus run: the screen's number, and the screen itself.
constexpr uint32_t kMenus = 0x80817DC4, kSceneNumber = 0x2A8, kScene = 0x2A4;
constexpr int kTitleScene = 1, kOpening = 2, kEnding = 3, kStarting = 10, kSaves = 13, kCharacters = 36, kMoreCharacters = 38;
constexpr uint32_t kSaveData = 0x804AC788, kSaves10 = 10;    // the number of the save in use is at +4

// Game::GAMESELECT_INFO, the settings of a match: 0x214 into Flag::Volatile's block.
constexpr uint32_t kVolatile = 0x8081727C, kSettings = 0x214, kPlayers = 4, kPlayerSize = 0x84;
constexpr uint32_t kMap = 0x214, kTarget = 0x218, kCash = 0x21C, kEasy = 0x226, kBroke = 0x229, kTutorial = 0x232;
constexpr uint32_t kName = 4, kComputer = 0x54, kLevel = 0x58, kController = 0x60;    // of each player
constexpr int kBoards = 18, kEasyBoards = 21, kCharacterCount = 26;                   // the easy set starts at 21

constexpr int kStep = 500, kMost = 99500;    // of the target

struct {
    int board = 0;    // one of the original boards, or a custom board's map number
    int target = 0, broke = 1;
    bool easy = true;
} g_match;
struct Named {
    std::string name;
    bool on = false;
};
std::vector<Named> g_boards, g_characters;
std::vector<CustomBoards::Choice> g_custom;
std::vector<std::string> g_customParts;  // the messages with their names
unsigned g_customVersion = 0;            // of the downloaded boards
uint32_t g_listsOf = 0;                  // the menus these lists were made for; 0: none
int g_customList = 0;                    // goes up with each new list of custom boards
int g_leastTarget = 0;
int g_going = 0;                         // frames left to press A through the title screen
bool g_start = false;
int g_scene = -1, g_sceneFrames = 0;     // the menu screen, and how long it has been there

int ReadInt(uint32_t address) { return static_cast<int32_t>(Memory::Read32(address)); }
uint32_t Settings() {
    const uint32_t block = Memory::Read32(kVolatile);
    return block == 0 ? 0 : block + kSettings;
}

std::string ReadName(uint32_t at) {
    std::string name;
    for (int i = 0; i < 17; ++i, at += 2) {
        const uint16_t c = Memory::Read16(at);
        if (c == 0) break;
        if (c < 0x80) name += static_cast<char>(c);
        else if (c < 0x800) (name += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3F));
        else ((name += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
    }
    return name;
}

// The custom board with this number, or nullptr.
const CustomBoards::Choice* Custom(int board) {
    const auto found = std::ranges::find(g_custom, static_cast<uint32_t>(board), &CustomBoards::Choice::map);
    return board < kBoards || found == g_custom.end() ? nullptr : &*found;
}
bool CanPlay(int board) { return board >= 0 && (board < static_cast<int>(g_boards.size()) ? g_boards[static_cast<size_t>(board)].on : Custom(board) != nullptr); }
std::string BoardName() {
    const CustomBoards::Choice* custom = Custom(g_match.board);
    return custom != nullptr ? custom->name : g_boards[static_cast<size_t>(g_match.board)].name;
}

// At most this many letters, and never half of one.
std::string Short(std::string name) {
    constexpr size_t kLongest = 60;
    if (name.size() <= kLongest) return name;
    size_t end = kLongest;
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
    return name.substr(0, end) + "\xE2\x80\xA6";
}

// There can be hundreds of them, more than fit in one message. Their names come from other people's files.
void ListCustomBoards() {
    g_customVersion = FsDownloads::BoardsVersion();
    g_custom = CustomBoards::Choices();
    constexpr size_t kMostBoards = 500, kPart = 50;
    if (g_custom.size() > kMostBoards) g_custom.resize(kMostBoards);
    g_customParts.clear();
    for (size_t from = 0; from == 0 || from < g_custom.size(); from += kPart) {
        std::string part = "{\"t\":\"boards\",\"from\":" + std::to_string(from) + ",\"boards\":[";
        for (size_t i = from; i < std::min(from + kPart, g_custom.size()); ++i)
            part += (i == from ? "{\"value\":" : ",{\"value\":") + std::to_string(g_custom[i].map) + ",\"easy\":" + (g_custom[i].easy ? "1" : "0") + ",\"name\":" + party::quote(Short(g_custom[i].name)) + '}';
        g_customParts.push_back(part + "]}");
    }
    ++g_customList;
}

// What the game suggests for a board. Its functions go by the rules in the settings.
void Suggest(CpuContext* ctx) {
    const uint32_t settings = Settings();
    if (settings == 0) return;
    const auto map = static_cast<uint32_t>(g_match.board);
    const uint8_t rules = Memory::Read8(settings + kEasy);
    Memory::Write8(settings + kEasy, g_match.easy ? 1 : 0);
    g_match.target = static_cast<int>(Call(ctx, 0x80211B8C, {map}));      // GetMapDefaultGoalMoney
    const int cash = static_cast<int>(Call(ctx, 0x80211C6C, {map}));      // GetMapDefaultInitMoney
    g_match.broke = std::clamp(static_cast<int>(Call(ctx, 0x80211F18, {map})), 1, 3);    // GetMapDefaultHasanPlayer
    Memory::Write8(settings + kEasy, rules);
    g_leastTarget = std::min((cash * 2 + kStep - 1) / kStep * kStep, g_match.target);
}

void MakeLists(CpuContext* ctx) {
    const FsGuest::Stack stack(ctx, kPlayerSize);
    g_boards.clear();
    for (int i = 0; i < kBoards; ++i)
        g_boards.push_back({MatchLog::NameOfBoard(i), Call(ctx, 0x8020F7A4, {static_cast<uint32_t>(i)}) != 0});    // IsMapReleased
    g_characters.clear();
    for (int i = 0; i < kCharacterCount; ++i) {
        Call(ctx, 0x801C6ECC, {stack.at(0), static_cast<uint32_t>(i)});    // _PLAYERINFO::CreatePlayer
        g_characters.push_back({ReadName(stack.at(kName)), Call(ctx, 0x80210A10, {static_cast<uint32_t>(i)}) != 0});    // IsTalentReleased
    }
    ListCustomBoards();
    if (!CanPlay(g_match.board)) g_match.board = 0;
    Suggest(ctx);
}

// A free character that is unlocked, or -1.
int AnyCharacter(const std::array<int, 4>& taken) {
    static std::mt19937 random{std::random_device{}()};
    std::vector<int> free;
    for (int i = 0; i < static_cast<int>(g_characters.size()); ++i)
        if (Playable(i) && std::ranges::find(taken, i) == taken.end()) free.push_back(i);
    return free.empty() ? -1 : free[random() % free.size()];
}

void StartMatch(CpuContext* ctx, uint32_t scene, const Players& players) {
    const uint32_t settings = Settings();
    if (settings == 0) return;
    // The people first, as the game expects them, and computer players in the places that are left.
    std::vector<int> controllers;
    for (int i = 0; i < 4; ++i)
        if (players[static_cast<size_t>(i)].here) controllers.push_back(i);
    if (controllers.empty()) return;
    FsPartyJoin::SettleForPhones();
    std::array<int, 4> characters = {-1, -1, -1, -1};
    for (size_t p = 0; p < controllers.size(); ++p) {
        const int wanted = players[static_cast<size_t>(controllers[p])].character;
        if (Playable(wanted) && std::ranges::find(characters, wanted) == characters.end()) characters[p] = wanted;
    }
    for (int& character : characters)
        if (character < 0 && (character = AnyCharacter(characters)) < 0) return;

    const FsGuest::Stack stack(ctx, 0x20);
    for (uint32_t p = 0; p < 4; ++p) {
        const uint32_t player = settings + kPlayers + p * kPlayerSize;
        const bool person = p < controllers.size();
        Call(ctx, 0x801C6ECC, {player, static_cast<uint32_t>(characters[p])});    // _PLAYERINFO::CreatePlayer
        Memory::Write32(player + kComputer, person ? 0 : 1);
        Memory::Write32(player + kLevel, person ? 0 : 1);
        Memory::Write32(player + kController, person ? static_cast<uint32_t>(controllers[p]) : 0);
    }
    Call(ctx, 0x8020CC4C, {1});                                          // SetGameModeType: Free Play
    Call(ctx, 0x8020CCEC, {1});                                          // SetPlayModeType: with friends
    Call(ctx, 0x8020CCFC, {4});                                          // SetNumPlayer
    Call(ctx, 0x8020CD0C, {static_cast<uint32_t>(controllers.size())});  // SetNumHumanPlayer
    Call(ctx, 0x8020D340, {1});                                          // SetRemoconUse: one each
    Memory::Write32(settings + kMap, static_cast<uint32_t>(g_match.board + (g_match.easy && g_match.board < kBoards ? kEasyBoards : 0)));
    Memory::Write32(settings + kTarget, static_cast<uint32_t>(g_match.target));
    Memory::Write32(settings + kCash, 0);    // the board's own
    Memory::Write8(settings + kEasy, g_match.easy ? 1 : 0);
    Memory::Write8(settings + kBroke, static_cast<uint8_t>(g_match.broke));
    Memory::Write8(settings + kTutorial, 0);
    Call(ctx, 0x801EEFDC, {0xFFFFFFFFu});                                // Sys::SetupGSI
    Call(ctx, 0x80167A78, {scene, kStarting, 1});                        // GameSceneBase::ChangeScene
    RT_LOG(RT_TAG_RUNTIME) << "Party mode: a phone starts a match on " << BoardName() << std::endl;
}

} // namespace

Stage Now() {
    const uint32_t menus = Memory::Read32(kMenus);
    if (menus == 0) return Stage::None;
    const int scene = ReadInt(menus + kSceneNumber);
    if (scene == kTitleScene || scene == kOpening || scene == kSaves) return Stage::Title;
    if (scene <= 0 || scene == kEnding || scene == kStarting || scene == kCharacters || scene == kMoreCharacters) return Stage::None;
    // A game with friends has no save in use.
    return Memory::Read32(kSaveData + 4) < kSaves10 || FsPartyJoin::OnTheWay() ? Stage::Menus : Stage::Title;
}

void EveryFrame(CpuContext* ctx, const Players& players) {
    const uint32_t menus = Memory::Read32(kMenus);
    const int scene = menus == 0 ? -1 : ReadInt(menus + kSceneNumber);
    g_sceneFrames = scene == g_scene ? g_sceneFrames + 1 : 0;
    g_scene = scene;
    if (g_going > 0) --g_going;
    const Stage stage = Now();
    if (stage != Stage::Menus) {
        g_listsOf = 0;
        g_start = false;
        return;
    }
    g_going = 0;
    if (g_sceneFrames < 30) return;    // still on its way in
    if (g_listsOf != menus) {
        MakeLists(ctx);
        g_listsOf = menus;
    } else if (g_customVersion != FsDownloads::BoardsVersion()) {
        ListCustomBoards();
        if (!CanPlay(g_match.board)) g_match = {.easy = g_match.easy};
    }
    if (g_match.target == 0) {
        const FsGuest::Stack stack(ctx);
        Suggest(ctx);
    }
    if (!std::exchange(g_start, false)) return;
    const uint32_t link = Memory::Read32(menus + kScene);    // a Task::Base::TaskLink, which leads to the screen
    if (const uint32_t screen = link == 0 ? 0 : Memory::Read32(link + 0x18); screen != 0) StartMatch(ctx, screen, players);
}

std::string Describe(int controller, bool lead, const Players& players) {
    using party::quote;
    const Stage stage = Now();
    std::string out = std::string(",\"lead\":") + (lead ? "1" : "0");
    if (stage == Stage::Title) return out + ",\"at\":\"title\",\"busy\":" + (g_going > 0 ? "1" : "0");
    if (stage == Stage::None || g_listsOf == 0) return out + ",\"at\":\"\"";
    out += ",\"at\":\"menus\",\"board\":" + std::to_string(g_match.board) + ",\"boardName\":" + quote(Short(BoardName())) + ",\"custom\":" + (g_match.board < kBoards ? "0" : "1") +",\"easy\":" + (g_match.easy ? "1" : "0") + ",\"target\":" + std::to_string(g_match.target) +
           ",\"step\":" + std::to_string(kStep) + ",\"least\":" + std::to_string(g_leastTarget) + ",\"most\":" + std::to_string(kMost) + ",\"broke\":" + std::to_string(g_match.broke);
    const auto list = [&](const char* name, const std::vector<Named>& all) {
        out += std::string(",\"") + name + "\":[";
        for (size_t i = 0; i < all.size(); ++i) out += (i ? ",{\"name\":" : "{\"name\":") + quote(all[i].name) + ",\"on\":" + (all[i].on ? "1}" : "0}");
        out += ']';
    };
    list("boards", g_boards);
    list("characters", g_characters);
    out += ",\"players\":[";
    for (size_t i = 0; i < players.size(); ++i)
        out += std::string(i ? "," : "") + "{\"here\":" + (players[i].here ? "1" : "0") + ",\"name\":" + quote(players[i].name) + ",\"character\":" + std::to_string(players[i].character) + '}';
    return out + "],\"character\":" + std::to_string(players[static_cast<size_t>(controller)].character);
}

const std::vector<std::string>& CustomBoardNames(int* version) {
    *version = g_customList;
    return g_customParts;
}

void Begin() {
    if (Now() == Stage::Title) g_going = 60 * 40;
}

void Set(const std::string& what, int value) {
    if (Now() != Stage::Menus || g_listsOf == 0) return;
    if (what == "board" && CanPlay(value)) {
        g_match.board = value;
        if (const CustomBoards::Choice* custom = Custom(value)) g_match.easy = custom->easy;    // it can stop the game under the others
        g_match.target = 0;    // what the game suggests, from the next frame on
    } else if (what == "easy" && (value == 0 || value == 1) && g_match.board < kBoards) {
        g_match.easy = value == 1;
        g_match.target = 0;
    } else if (what == "target" && g_match.target != 0) {
        g_match.target = std::clamp(value - (value % kStep + kStep) % kStep, g_leastTarget, kMost);
    } else if (what == "broke" && value >= 1 && value <= 3) {
        g_match.broke = value;
    }
}

bool Playable(int character) { return character >= 0 && character < static_cast<int>(g_characters.size()) && g_characters[static_cast<size_t>(character)].on; }

void Start() {
    if (Now() == Stage::Menus && g_match.target != 0) g_start = true;
}

bool PressesA() { return g_going > 0 && g_sceneFrames > 60 && g_sceneFrames % 40 < 4; }

} // namespace FsPartySetup
