// Writes the match log. Rules of the game are wrapped at the end of this file; what they did is found by comparing
// the game's board (Gm::g_board) before and after, so the log shows what really changed, whoever changed it.
//
// Two files for each match: .txt to read, and .jsonl with one event in each line for tools and for playing a match
// again, which is why it also has the random seed, the settings, the mods and every decision.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include <imgui.h>
#include <toml.hpp>

#include "abi_bridge.h"
#include "custom_boards.h"
#include "fs_big_saves.h"
#include "fs_chatter.h"
#include "fs_dice.h"
#include "fs_guest.h"
#include "fs_jump.h"
#include "fs_match_log.h"
#include "fs_match_setup.h"
#include "fs_online_match.h"
#include "fs_mod_cards.h"
#include "fs_mod_memory.h"
#include "fs_mods.h"
#include "fs_replay.h"
#include "fs_seats.h"
#include "fs_shared_replay.h"
#include "fs_test_cpu.h"
#include "fs_test_play.h"
#include "fs_trades.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_config.h"
#include "runtime_log.h"

namespace MatchLog {
namespace {

// ---- the game's own data ----

constexpr uint32_t kBoard = 0x8054CE18u, kBoardSize = 0x5740u;
constexpr uint32_t kSquareSize = 0x54u, kDistricts = 0x2A00u, kDistrictSize = 0x78u, kPlayers = 0x2FA0u, kPlayerSize = 0x4DCu;
constexpr int kMostSquares = 128, kMostDistricts = 12, kMostPlayers = 7;    // three of the players are guests, such as slimes
constexpr uint32_t kMap = 0x53F0u, kEasy = 0x53F4u, kLayout = 0x53F8u, kTurnCount = 0x53FCu, kBaseSalary = 0x5400u, kSalaryStep = 0x5404u;
constexpr uint32_t kStartCash = 0x5408u, kTarget = 0x540Cu, kSquareCount = 0x5414u, kDistrictCount = 0x5420u, kLargestRoll = 0x5424u;
constexpr uint32_t kCurrentPlayer = 0x5448u;
constexpr uint32_t kLevel = 0x400u, kCash = 0x408u, kPosition = 0x40Cu, kStock = 0x414u, kSuits = 0x444u, kActive = 0x470u;
constexpr uint32_t kNetWorth = 0x4B0u, kStockValue = 0x4B4u, kShopValue = 0x4B8u;
constexpr uint32_t kType = 0x4Du, kDistrict = 0x18u, kNameId = 0x1Fu, kOwner = 0x20u, kValue = 0x2Cu, kPrice = 0x40u, kStops = 0x4Au;

constexpr uint32_t kSeed = 0x80814D68u;             // Gm::Random: four words
constexpr uint32_t kSettings = 0x8081727Cu;         // Flag::Volatile's block; the match settings are 0x214 into it
constexpr uint32_t kSettingsOffset = 0x214u, kSettingsSize = 0x250u, kPlayerInfo = 4u, kPlayerInfoSize = 0x84u;
constexpr uint32_t kMessages = 0x8054BB70u;         // Message::Manager
constexpr uint32_t kMaps = 0x80428CC8u, kMapSize = 0x38u, kMapCount = 48;
constexpr uint32_t kSquareNames = 0x80475048u, kDistrictNames = 0x804172D8u, kCardTexts = 0x804170D8u;
constexpr uint32_t kProgressMode = 0x38u;
constexpr int kModeTurnBegins = 3;

using Board = std::array<uint8_t, kBoardSize>;

// What is watched, by where it is in a player, square or district.
struct Field { const char* name; uint32_t offset; int bytes; };
constexpr Field kPlayerFields[] = {
    {"level", kLevel, 4}, {"cash", kCash, 4}, {"position", kPosition, 4},
    {"spade", kSuits, 1}, {"heart", kSuits + 1, 1}, {"diamond", kSuits + 2, 1}, {"club", kSuits + 3, 1}, {"suit_yourself", kSuits + 4, 1},
    {"next_roll", 0x458u, 4}, {"commission", 0x45Cu, 4}, {"bankrupt", 0x464u, 4}, {"active", kActive, 1}, {"reached_target", 0x471u, 1},
};
constexpr Field kSquareFields[] = {
    {"type", kType, 1}, {"owner", kOwner, 4}, {"value", kValue, 4}, {"price", kPrice, 4}, {"most_capital", 0x44u, 4},
    {"for_sale", 0x50u, 1}, {"closed", 0x51u, 1},
};
constexpr Field kDistrictFields[] = {{"stock_price", 0x68u, 4}};

enum class Of { Player, Square, District, Match };
struct Change { Of of; int index; std::string field; int district; int from, to; };

// ---- state ----

std::atomic<bool> g_on{false};
std::atomic<bool> g_loaded{false};
int g_depth = 0;                    // steps inside each other
Board g_before{};                   // the board as last logged
std::ofstream g_text, g_lines;
bool g_open = false;
uint32_t g_frame = 0;               // of this match
int g_mode = -1;
int g_turn = -1;                    // the turn count last announced
std::array<uint32_t, 4> g_seed{};   // before the match was made
std::string g_settings;             // the match settings then, in hex
bool g_seenStart = false;
struct ModAnswer { const char* event; int player, before, after; };
std::vector<ModAnswer> g_answers;
std::vector<ModAnswer> g_told;      // those of this turn that would only repeat themselves
std::string g_roll, g_rollLine;     // The die is rolled again in every frame it spins. Only the last roll counts.

void KeepRoll() {
    if (g_roll.empty()) return;
    g_text << g_roll << std::flush;
    g_lines << g_rollLine << std::flush;
    g_roll.clear();
    g_rollLine.clear();
}

void LoadSwitch() {
    if (g_loaded.exchange(true)) return;
    try {
        const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
        g_on = toml::find_or(file, "match_log", "enabled", false);
    } catch (const std::exception&) {
        g_on = false;
    }
}

// ---- reading ----

int Get(const Board& board, uint32_t at, int bytes = 4) {
    if (bytes == 1) return static_cast<int8_t>(board[at]);
    if (bytes == 2) return static_cast<int16_t>(board[at] << 8 | board[at + 1]);
    return static_cast<int32_t>(uint32_t{board[at]} << 24 | uint32_t{board[at + 1]} << 16 | uint32_t{board[at + 2]} << 8 | board[at + 3]);
}

uint32_t PlayerAt(int player) { return kPlayers + static_cast<uint32_t>(player) * kPlayerSize; }
uint32_t SquareAt(int square) { return static_cast<uint32_t>(square) * kSquareSize; }
uint32_t DistrictAt(int district) { return kDistricts + static_cast<uint32_t>(district) * kDistrictSize; }
int Squares(const Board& board) { return std::clamp(Get(board, kSquareCount), 0, kMostSquares); }
int Districts(const Board& board) { return std::clamp(Get(board, kDistrictCount), 0, kMostDistricts); }

void Now(Board& board) { std::memcpy(board.data(), Memory::GetPointer(kBoard, kBoardSize), kBoardSize); }

std::array<uint32_t, 4> Seed() {
    std::array<uint32_t, 4> seed;
    for (uint32_t i = 0; i < 4; ++i) seed[i] = Memory::Read32(kSeed + i * 4);
    return seed;
}

std::string Hex(const std::string& bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string text;
    for (const char c : bytes) {
        const auto byte = static_cast<uint8_t>(c);
        text += digits[byte >> 4];
        text += digits[byte & 15];
    }
    return text;
}

std::string Hex(uint32_t at, uint32_t size) {
    std::string bytes;
    for (uint32_t i = 0; i < size; ++i) bytes += static_cast<char>(Memory::Read8(at + i));
    return Hex(bytes);
}

// A message of the game in the language it runs in, without the game's own marks such as line breaks.
std::string Message(uint32_t message) {
    for (const uint32_t table : {kMessages + 0x4u, kMessages + 0x18u}) {
        const uint32_t buckets = Memory::Read32(table), first = Memory::Read32(table + 4);
        if (buckets == 0 || Memory::Read32(table + 8) == 0) continue;
        uint32_t node = Memory::Read32(first + message % buckets * 4);
        while (node != 0 && Memory::Read32(node) != message) node = Memory::Read32(node + 8);
        if (node == 0) continue;
        std::string text;
        uint32_t at = Memory::Read32(node + 4);
        bool mark = false;
        while (const char c = static_cast<char>(Memory::Read8(at++))) {
            if (c == '<') {
                mark = true;
                const std::string tag = "turnpl>";
                bool player = true;
                for (uint32_t i = 0; i < tag.size() && player; ++i) player = static_cast<char>(Memory::Read8(at + i)) == tag[i];
                const auto is = [&](uint32_t i, char c) { return static_cast<char>(Memory::Read8(at + i)) == c; };
                if (player) text += "this player";
                else if (is(0, 'n') && is(1, '>')) text += ' ';
                else if (is(0, 'd') && is(1, 'i') && is(2, '_')) text += static_cast<char>(Memory::Read8(at + 3));    // a picture of a die
            } else if (c == '>' && mark) {
                mark = false;
            } else if (!mark) {
                text += c;
            }
            if (text.size() > 400) break;
        }
        return text;
    }
    return {};
}

} // namespace

std::string PlayerName(int player) {
    if (player < 0) return "nobody";
    if (player < 4) {
        // UTF-16, 0x4 into the player's settings.
        uint32_t at = Memory::Read32(kSettings);
        std::string name;
        if (at != 0) {
            at += kSettingsOffset + kPlayerInfo + static_cast<uint32_t>(player) * kPlayerInfoSize + 4;
            for (int i = 0; i < 16; ++i, at += 2) {
                const uint32_t c = Memory::Read16(at);
                if (c == 0) break;
                if (c >= 0xD800 && c < 0xE000) continue;
                if (c < 0x80) {
                    name += static_cast<char>(c);
                } else if (c < 0x800) {
                    name += static_cast<char>(0xC0 | c >> 6);
                    name += static_cast<char>(0x80 | (c & 0x3F));
                } else {
                    name += static_cast<char>(0xE0 | c >> 12);
                    name += static_cast<char>(0x80 | (c >> 6 & 0x3F));
                    name += static_cast<char>(0x80 | (c & 0x3F));
                }
            }
        }
        if (!name.empty()) return name;
        return "Player " + std::to_string(player + 1);
    }
    return "Guest " + std::to_string(player - 3);
}

namespace {

bool IsShop(int type) { return type == 0 || type == 0x37; }

std::string SquareName(const Board& board, int square) {
    if (square < 0 || square >= Squares(board)) return "no square";
    const uint32_t at = SquareAt(square);
    const int type = Get(board, at + kType, 1);
    std::string name;
    if (type == 0) {
        int id = Get(board, at + kNameId, 1);
        if (id >= 99) id = id == 107 ? -2 : id == 106 ? -1 : id - 108;
        if (id != 0) name = Message(static_cast<uint32_t>(5332 + id));
        if (name.empty()) name = "Shop";
    } else if (type == 0x30) {
        name = "Vacant plot";
    } else if (type == 0x37) {
        name = "Three-star shop";
    } else if (type == 0x2E) {
        name = "Event square";
    } else if (type > 0 && type < 58) {
        name = Message(Memory::Read32(kSquareNames + static_cast<uint32_t>(type) * 20));
        static constexpr const char* suits[] = {" (spade)", " (heart)", " (diamond)", " (club)"};
        if (type >= 3 && type <= 10) name += suits[(type - 3) % 4];
    }
    if (name.empty()) name = "Square of type " + std::to_string(type);
    return name + " #" + std::to_string(square);
}

std::string DistrictName(const Board& board, int district) {
    const int map = Get(board, kMap);
    if (map >= 0) {
        const uint32_t entry = kDistrictNames + static_cast<uint32_t>(map % 21) * 8;
        const uint32_t count = Memory::Read32(entry + 4);
        const std::string name = count == 0 ? "" : Message(Memory::Read32(entry) + static_cast<uint32_t>(district) % count);
        if (name.size() > 1) return name;
    }
    return std::string("district ") + static_cast<char>('A' + district);
}

std::string BoardName(const Board& board) {
    const int map = Get(board, kMap);
    std::string name;
    if (map >= 0 && map < static_cast<int>(kMapCount)) name = Message(Memory::Read32(kMaps + static_cast<uint32_t>(map) * kMapSize));
    if (const auto* custom = CustomBoards::Current()) name = boardfile::textFor(custom->settings.name, FsGuest::Language());
    return name.empty() ? "Board " + std::to_string(map) : name;
}

// ---- writing ----

std::string Quote(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out + '"';
}

std::string Words(const std::array<uint32_t, 4>& words) {
    std::string out = "[";
    for (const uint32_t word : words) out += (out.size() > 1 ? "," : "") + std::to_string(word);
    return out + "]";
}

// Every line goes to the disk at once, so that a crash still leaves what led to it.
void Line(const std::string& json) {
    KeepRoll();
    g_lines << "{\"frame\":" << g_frame << ',' << json << "}\n" << std::flush;
}
void Say(const std::string& text) {
    KeepRoll();
    g_text << text << '\n' << std::flush;
}

std::string Signed(int number) { return (number > 0 ? "+" : "") + std::to_string(number); }

// Players and squares are counted from 1 and from 0, as the game's screens and the board editor do.
std::string FactsJson(const std::vector<Fact>& facts) {
    std::string out;
    for (const auto& [name, value] : facts)
        out += ',' + Quote(name) + ':' + std::to_string(std::strcmp(name, "player") == 0 ? value + 1 : value);
    return out;
}

int Find(const std::vector<Fact>& facts, const char* name, int otherwise = -1) {
    for (const auto& [key, value] : facts)
        if (std::strcmp(key, name) == 0) return value;
    return otherwise;
}

std::vector<Change> Compare(const Board& before, const Board& after) {
    std::vector<Change> changes;
    const auto field = [&](Of of, int index, uint32_t base, const Field& f) {
        const int from = Get(before, base + f.offset, f.bytes), to = Get(after, base + f.offset, f.bytes);
        if (from != to) changes.push_back({of, index, f.name, -1, from, to});
    };
    const int districts = Districts(after);
    for (int i = 0; i < kMostPlayers; ++i) {
        for (const Field& f : kPlayerFields) field(Of::Player, i, PlayerAt(i), f);
        for (int d = 0; d < districts; ++d) {
            const uint32_t at = PlayerAt(i) + kStock + static_cast<uint32_t>(d) * 4;
            if (Get(before, at) != Get(after, at)) changes.push_back({Of::Player, i, "stock", d, Get(before, at), Get(after, at)});
        }
    }
    for (int i = 0; i < Squares(after); ++i)
        for (const Field& f : kSquareFields) field(Of::Square, i, SquareAt(i), f);
    for (int i = 0; i < districts; ++i)
        for (const Field& f : kDistrictFields) field(Of::District, i, DistrictAt(i), f);
    if (Get(before, kLayout) != Get(after, kLayout)) changes.push_back({Of::Match, 0, "layout", -1, Get(before, kLayout), Get(after, kLayout)});
    return changes;
}

std::string ChangesJson(const std::vector<Change>& changes) {
    std::string out;
    for (const Change& c : changes) {
        out += out.empty() ? ",\"changes\":[" : ",";
        out += '{';
        if (c.of == Of::Player) out += "\"player\":" + std::to_string(c.index + 1) + ',';
        else if (c.of == Of::Square) out += "\"square\":" + std::to_string(c.index) + ',';
        else if (c.of == Of::District) out += "\"district\":" + std::to_string(c.index) + ',';
        if (c.district >= 0) out += "\"district\":" + std::to_string(c.district) + ',';
        // Owners are players, so they are counted from 1 too, and 0 is nobody.
        const int shift = c.field == "owner" ? 1 : 0;
        out += "\"what\":" + Quote(c.field) + ",\"from\":" + std::to_string(c.from + shift) + ",\"to\":" + std::to_string(c.to + shift) + '}';
    }
    return out.empty() ? out : out + ']';
}

std::string DescribeChanges(const Board& after, const std::vector<Change>& changes) {
    std::string lines;
    static const std::array<std::pair<const char*, const char*>, 5> suits = {{
        {"spade", "spade"}, {"heart", "heart"}, {"diamond", "diamond"}, {"club", "club"}, {"suit_yourself", "Suit Yourself card"}}};
    const auto fromTo = [](const Change& c) { return std::to_string(c.from) + " to " + std::to_string(c.to) + " (" + Signed(c.to - c.from) + ")"; };
    for (const Change& c : changes) {
        std::string line;
        if (c.of == Of::Player) {
            const std::string who = PlayerName(c.index);
            const auto suit = std::find_if(suits.begin(), suits.end(), [&](const auto& s) { return c.field == s.first; });
            if (suit != suits.end()) line = who + (c.to > c.from ? " gets a " : " uses a ") + suit->second;
            else if (c.field == "cash") line = who + ": cash " + fromTo(c);
            else if (c.field == "level") line = who + ": level " + std::to_string(c.from + 1) + " to " + std::to_string(c.to + 1);
            else if (c.field == "stock") line = who + ": stock in " + DistrictName(after, c.district) + " " + fromTo(c);
            else if (c.field == "bankrupt" && c.to > 0) line = who + " is bankrupt";
            else if (c.field == "reached_target" && c.to > 0) line = who + " has reached the target";
            else if (c.field == "position") continue;    // the event itself says where to
            else line = who + ": " + c.field + " " + std::to_string(c.from) + " to " + std::to_string(c.to);
        } else if (c.of == Of::Square) {
            const std::string what = SquareName(after, c.index);
            if (c.field == "owner") line = what + ": owner " + PlayerName(c.from) + " to " + PlayerName(c.to);
            else if (c.field == "most_capital") continue;
            else if (c.field == "closed") line = what + (c.to ? " closes" : " opens");
            else if (c.field == "value" || c.field == "price") line = what + ": " + (c.field == "value" ? "shop value " : "price ") + fromTo(c);
            else line = what + ": " + c.field + " " + std::to_string(c.from) + " to " + std::to_string(c.to);
        } else if (c.of == Of::District) {
            line = DistrictName(after, c.index) + ": stock price " + fromTo(c);
        } else {
            line = c.field + " " + std::to_string(c.from) + " to " + std::to_string(c.to);
        }
        lines += "\n      " + line;
    }
    return lines;
}

// What the event was, in words.
std::string Headline(const std::string& event, const std::vector<Fact>& facts, const Board& before, const Board& after) {
    const int current = Get(before, kCurrentPlayer);
    const std::string who = PlayerName(Find(facts, "player", current));
    const int square = Find(facts, "square");
    const std::string where = SquareName(event == "build" || event == "rebuild" ? after : before, square);
    const auto number = [&](const char* name) { return std::to_string(Find(facts, name)); };
    if (event == "roll") return who + " rolls " + number("value");
    if (event == "pass") return who + " moves to " + where;
    if (event == "step_back") return who + " takes a step back to " + SquareName(after, Get(after, PlayerAt(std::max(current, 0)) + kPosition));
    if (event == "land") return who + " stops at " + where;
    if (event == "warp") return who + " is moved to " + where;
    if (event == "buy_shop") return who + " buys " + where;
    if (event == "shop_changes_hands") return where + " goes to " + PlayerName(Find(facts, "buyer")) + " for " + number("price");
    if (event == "buy_out") return who + " buys out " + where;
    if (event == "trade") return "A trade: " + where + " for " + SquareName(before, Find(facts, "square_back"));
    if (event == "build") return who + " builds on " + where;
    if (event == "rebuild") return who + " rebuilds " + where;
    if (event == "sell_shop") return who + " sells " + where;
    if (event == "buy_stock") return who + " buys " + number("amount") + " stocks in " + DistrictName(before, Find(facts, "district"));
    if (event == "sell_stock") return who + " sells " + number("amount") + " stocks in " + DistrictName(before, Find(facts, "district"));
    if (event == "invest") return who + " invests " + number("amount") + " in " + where;
    if (event == "arcade_opens") return "An arcade game opens";
    if (event == "arcade") return "Result of an arcade game";
    if (event == "end_turn") return "End of turn";
    if (event == "card") {
        const int card = Find(facts, "card");
        std::string text = FsModCards::Text(static_cast<uint32_t>(card));
        for (std::size_t at; (at = text.find("<n>")) != std::string::npos;) text.replace(at, 3, " ");
        if (text.empty() && card >= 1 && card <= 128) text = Message(Memory::Read32(kCardTexts + static_cast<uint32_t>(card - 1) * 4));
        return who + " plays venture card " + std::to_string(card) + (text.empty() ? "" : ": " + text);
    }
    if (event == "land_card") return "Mods choose " + (Find(facts, "card") == 0 ? "no card" : "venture card " + number("card")) + " for stopping on " + where;
    if (event == "given_card") return who + " gets venture card " + number("card") + " from a mod";
    if (event == "audience") return "The audience has voted: " + number("votes_1") + ", " + number("votes_2") + ", " + number("votes_3") + " and " + number("votes_4") + " votes for the choices";
    if (event == "hand_over") return who + " leaves the seat to the computer";
    if (event == "time_up") return who + " has no time left, so the computer finishes this turn";
    if (event == "take_back") return who + " is back";
    if (event == "concede") return who + " concedes";
    if (event == "concede_ends") return "The match ends because players conceded. The winner is " + who;
    if (event == "mods_changed") return "The player's mods changed";
    if (event == "restored") return "The match goes back to an earlier point";
    return "Other changes (step " + number("mode") + " of the game)";
}

std::string Standings(const Board& board) {
    std::string out = ",\"standings\":[";
    for (int i = 0; i < 4; ++i) {
        const uint32_t at = PlayerAt(i);
        out += (i ? "," : "") + std::string("{\"player\":") + std::to_string(i + 1) + ",\"level\":" + std::to_string(Get(board, at + kLevel) + 1);
        out += ",\"cash\":" + std::to_string(Get(board, at + kCash)) + ",\"stock_value\":" + std::to_string(Get(board, at + kStockValue));
        out += ",\"shop_value\":" + std::to_string(Get(board, at + kShopValue)) + ",\"net_worth\":" + std::to_string(Get(board, at + kNetWorth)) + '}';
    }
    return out + ']';
}

void SayStandings(const Board& board) {
    std::string line;
    for (int i = 0; i < 4; ++i) {
        const uint32_t at = PlayerAt(i);
        line += (i ? "; " : "  Net worth: ") + PlayerName(i) + " " + std::to_string(Get(board, at + kNetWorth)) + " (cash " + std::to_string(Get(board, at + kCash)) + ")";
    }
    Say(line);
}

// How a salary was made up. The rule is Gm::Board::CalcSalary's; whatever was paid beyond it came from mods.
void Salary(const Board& before, const std::vector<Change>& changes) {
    const int player = Get(before, kCurrentPlayer);
    const auto of = [&](const char* field) {
        return std::find_if(changes.begin(), changes.end(), [&](const Change& c) { return c.of == Of::Player && c.index == player && c.field == field; });
    };
    const auto level = of("level"), cash = of("cash");
    if (level == changes.end() || cash == changes.end() || level->to <= level->from) return;
    const int base = Get(before, kBaseSalary);
    const int promotion = Get(before, kSalaryStep) * (Get(before, PlayerAt(player) + kLevel) + 1);
    const int shops = Get(before, PlayerAt(player) + kShopValue) / 10;
    const int paid = cash->to - cash->from, mods = paid - base - promotion - shops;
    Line("\"event\":\"salary\",\"player\":" + std::to_string(player + 1) + ",\"base\":" + std::to_string(base) + ",\"promotion\":" + std::to_string(promotion) +
         ",\"shops\":" + std::to_string(shops) + ",\"mods\":" + std::to_string(mods) + ",\"paid\":" + std::to_string(paid));
    Say("    Salary " + std::to_string(paid) + ": base " + std::to_string(base) + ", promotion " + std::to_string(promotion) + ", a tenth of the shop value " +
        std::to_string(shops) + (mods != 0 ? ", mods " + Signed(mods) : ""));
}

// The game asks for a salary and whether it is due on every square, for its own planning too. An amount counts when it was
// paid, and the other answer once in a turn.
void KeepNewAnswers(const std::vector<Change>& changes) {
    const auto same = [](const ModAnswer& a, const ModAnswer& b) {
        return std::strcmp(a.event, b.event) == 0 && a.player == b.player && a.before == b.before && a.after == b.after;
    };
    std::vector<ModAnswer> kept;
    for (const ModAnswer& a : g_answers) {
        if (std::strcmp(a.event, "salary") == 0) {
            const bool paid = std::any_of(changes.begin(), changes.end(), [&](const Change& c) { return c.of == Of::Player && c.index == a.player && c.field == "cash"; });
            if (!paid) continue;
        } else if (std::strcmp(a.event, "can_collect_salary") == 0) {
            if (std::any_of(g_told.begin(), g_told.end(), [&](const ModAnswer& b) { return same(a, b); })) continue;
            g_told.push_back(a);
        }
        if (std::none_of(kept.begin(), kept.end(), [&](const ModAnswer& b) { return same(a, b); })) kept.push_back(a);
    }
    g_answers = std::move(kept);
}

// Logs what changed since the last time as the doing of an event. Without one, only if something did change.
void Flush(const char* event, std::vector<Fact> facts) {
    static Board after;
    Now(after);
    if (event == nullptr && after == g_before) return;
    std::vector<Change> changes = Compare(g_before, after);
    std::string name = event == nullptr ? "other" : event;
    if (event == nullptr) {
        // Gm::Board::StopPlace counts the stops at a square.
        for (int i = 0; i < Squares(after); ++i) {
            if (Get(after, SquareAt(i) + kStops, 2) <= Get(g_before, SquareAt(i) + kStops, 2)) continue;
            name = "land";
            facts = {{"player", Get(after, kCurrentPlayer)}, {"square", i}};
        }
        if (name == "other") {
            if (changes.empty()) {
                g_before = after;
                return;
            }
            facts = {{"mode", g_mode}};
        }
    }
    KeepNewAnswers(changes);
    std::string answers;
    for (const ModAnswer& a : g_answers)
        answers += (answers.empty() ? "" : ",") + std::string("{\"event\":") + Quote(a.event) + ",\"player\":" + std::to_string(a.player + 1) +
                   ",\"game\":" + std::to_string(a.before) + ",\"mods\":" + std::to_string(a.after) + '}';
    const std::string details = DescribeChanges(after, changes);
    if (name == "roll" && changes.empty() && answers.empty()) {
        if (Find(facts, "value") <= 0) {    // the player went back without rolling
            g_roll.clear();
            g_rollLine.clear();
            g_before = after;
            return;
        }
        g_roll = "    " + Headline(name, facts, g_before, after) + '\n';
        g_rollLine = "{\"frame\":" + std::to_string(g_frame) + ",\"event\":\"roll\"" + FactsJson(facts) + "}\n";
        g_before = after;
        return;
    }
    Line("\"event\":" + Quote(name) + FactsJson(facts) + (answers.empty() ? "" : ",\"mod_answers\":[" + answers + "]") + ChangesJson(changes));
    if ((name != "end_turn" && name != "other") || !details.empty()) Say("    " + Headline(name, facts, g_before, after));
    std::string mods;
    for (const ModAnswer& a : g_answers)
        mods += "\n      Mods changed " + std::string(a.event) + " for " + PlayerName(a.player) + ": " + std::to_string(a.before) + " to " + std::to_string(a.after);
    g_answers.clear();
    if (!(mods + details).empty()) Say((mods + details).substr(1));
    if (name == "pass") Salary(g_before, changes);
    g_before = after;
}

void Start() {
    std::error_code error;
    std::filesystem::create_directories(Folder(), error);
    Now(g_before);
    const std::string board = BoardName(g_before);
    std::string file;
    const std::time_t now = std::time(nullptr);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H-%M-%S", std::localtime(&now));
    for (const char c : board)
        if (static_cast<unsigned char>(c) < 0x80 && (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '-')) file += c;
    const auto path = Folder() / (std::string(stamp) + " " + file);
    g_text.open(path.string() + ".txt", std::ios::binary);
    g_lines.open(path.string() + ".jsonl", std::ios::binary);
    if (!g_text || !g_lines) {
        RT_LOG(RT_TAG_RUNTIME) << "the match log could not be written to " << RuntimeConfigFile::PathToUtf8(Folder()) << std::endl;
        g_text.close();
        g_lines.close();
        g_on = false;
        return;
    }
    g_open = true;
    RT_LOG(RT_TAG_RUNTIME) << "Match log: " << RuntimeConfigFile::PathToUtf8(path) << ".txt" << std::endl;

    const int turns = Get(g_before, kTurnCount);
    std::string json = "\"event\":\"start\",\"version\":1,\"time\":" + std::to_string(now) + ",\"board\":" + std::to_string(Get(g_before, kMap)) + ",\"board_name\":" + Quote(board);
    json += ",\"rules\":" + Quote(Get(g_before, kEasy) ? "easy" : "standard") + ",\"target\":" + std::to_string(Get(g_before, kTarget));
    json += ",\"start_cash\":" + std::to_string(Get(g_before, kStartCash)) + ",\"base_salary\":" + std::to_string(Get(g_before, kBaseSalary));
    json += ",\"salary_step\":" + std::to_string(Get(g_before, kSalaryStep)) + ",\"largest_roll\":" + std::to_string(Get(g_before, kLargestRoll));
    // A log that was switched on during a match has no beginning to play again from.
    json += std::string(",\"from_the_beginning\":") + (g_seenStart && turns == 0 && g_frame <= 1 ? "true" : "false");
    // An online match has what all players drew in the log. The replay of one hasn't, so that can't be played again itself.
    if (OnlineMatch::Playing() || SharedReplay::On()) json += std::string(",\"shared_draws\":") + (OnlineMatch::FromTheStart() ? "true" : "false");
    json += ",\"trade_offers\":" + std::to_string(FsTrades::Limit());
    json += ",\"seed\":" + (g_seenStart ? Words(g_seed) : "null") + ",\"settings\":" + (g_seenStart ? Quote(g_settings) : "null") + ",\"mods\":[";
    std::string mods;
    for (const auto& mod : FsMods::Loaded()) {
        json += (mods.empty() ? "" : ",") + std::string("{\"name\":") + Quote(mod.name) + ",\"hash\":" + Quote(mod.hash) + ",\"on\":" + (mod.active ? "true" : "false") + '}';
        mods += (mods.empty() ? "" : ", ") + mod.name + (mod.active ? "" : " (switched off)");
    }
    json += "]";
    // The parts of it that are not in the settings, such as the scripts and the ready cash, are needed to play again.
    const auto* setup = FsMatchSetup::Current();
    if (setup) json += ",\"match_setup\":" + Quote(Hex(matchsetup::write(*setup)));
    json += ",\"players\":[";
    for (int i = 0; i < 4; ++i) json += (i ? "," : "") + Quote(PlayerName(i));
    json += "],\"squares\":[";
    for (int i = 0; i < Squares(g_before); ++i) {
        const uint32_t at = SquareAt(i);
        json += (i ? "," : "") + std::string("{\"name\":") + Quote(SquareName(g_before, i)) + ",\"type\":" + std::to_string(Get(g_before, at + kType, 1));
        if (IsShop(Get(g_before, at + kType, 1)))
            json += ",\"district\":" + std::to_string(Get(g_before, at + kDistrict, 1)) + ",\"value\":" + std::to_string(Get(g_before, at + kValue)) +
                    ",\"price\":" + std::to_string(Get(g_before, at + kPrice)) + ",\"owner\":" + std::to_string(Get(g_before, at + kOwner) + 1);
        json += '}';
    }
    Line(json + ']' + Standings(g_before));

    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", std::localtime(&now));
    Say(board + ", " + (Get(g_before, kEasy) ? "Easy Rules" : "Standard Rules") + ", " + stamp);
    Say("Target " + std::to_string(Get(g_before, kTarget)) + ", largest roll " + std::to_string(Get(g_before, kLargestRoll)) + ", salary " +
        std::to_string(Get(g_before, kBaseSalary)) + " + " + std::to_string(Get(g_before, kSalaryStep)) + " for each level + a tenth of the shop value");
    Say("Mods: " + (mods.empty() ? "none" : mods));
    if (setup) Say("Tournament preset: " + setup->name);
    if (turns > 0) Say("The log starts in the middle of the match.");
    SayStandings(g_before);
    g_turn = -1;
}

void Stop() {
    KeepRoll();
    g_open = false;
    g_text.close();
    g_lines.close();
}

} // namespace

std::string NameOfBoard(int map) {
    return map >= 0 && map < static_cast<int>(kMapCount) ? Message(Memory::Read32(kMaps + static_cast<uint32_t>(map) * kMapSize)) : "";
}
std::string NameOfSquare(int square) {
    static Board board;
    Now(board);
    const std::string name = SquareName(board, square);
    return name.substr(0, name.rfind(" #"));
}
std::string NameOfType(int type) {
    if (type == 0x37) return Message(3378);    // "Three-star shop": the game's list has no name for it
    return Message(Memory::Read32(kSquareNames + static_cast<uint32_t>(type) * 20));
}
std::string NameOfDistrict(int district) {
    static Board board;
    Now(board);
    return DistrictName(board, district);
}
std::string BoardName() {
    static Board board;
    Now(board);
    return BoardName(board);
}

std::filesystem::path Folder() { return RuntimeConfigFile::ResolveConfigPath().parent_path() / "match-logs"; }

Step::Step(const char* event, std::initializer_list<Fact> facts) : event_(event), counted_(g_on) {
    if (!counted_) return;
    if (g_depth++ > 0) return;
    if (g_open) Flush(nullptr, {});
    facts_ = facts;
}

Step::~Step() {
    if (!counted_ || --g_depth > 0 || !g_open) return;
    Flush(event_, std::move(facts_));
}

void Step::Add(Fact fact) { facts_.push_back(fact); }

void Event(const char* event, std::initializer_list<Fact> facts) {
    if (g_on && g_open) {
        Flush(nullptr, {});
        Flush(event, facts);
    }
}

void Decision(uint32_t data) {
    if (!g_on || !g_open) return;
    // Game::ST_PROGRESS_STREAM_DATA: 0x18 bytes, the mode first and the player at 5.
    Line("\"event\":\"decision\",\"player\":" + std::to_string(static_cast<int8_t>(Memory::Read8(data + 5)) + 1) + ",\"mode\":" +
         std::to_string(static_cast<int16_t>(Memory::Read16(data))) + ",\"data\":" + Quote(Hex(data, 0x18)) +
         ",\"random\":" + Words(Seed()));
}

void Data(const std::string& json) {
    if (g_on && g_open) Line(json);
}

void ModChanged(const char* event, int player, int before, int after) {
    if (g_on && g_open && g_depth > 0 && before != after) g_answers.push_back({event, player, before, after});
}

void MatchStarting() {
    LoadSwitch();
    // Kept even while the log is off, since it can be switched on during the match.
    g_seed = Seed();
    const uint32_t settings = Memory::Read32(kSettings);
    g_settings = settings == 0 ? "" : Hex(settings + kSettingsOffset, kSettingsSize);
    g_seenStart = true;
    g_frame = 0;
    g_depth = 0;
    g_mode = -1;
}

void Tick(uint32_t progress) {
    ++g_frame;
    if (!g_on) {
        if (g_open) Stop();
        return;
    }
    g_mode = static_cast<int>(Memory::Read32(progress + kProgressMode));
    if (!g_open) {
        if (static_cast<int32_t>(Memory::Read32(kBoard + kSquareCount)) <= 0) return;
        Start();
        if (!g_open) return;
    }
    const int turn = static_cast<int>(Memory::Read32(kBoard + kTurnCount));
    if (g_mode == kModeTurnBegins && turn != g_turn) {
        Flush(nullptr, {});
        g_turn = turn;
        g_told.clear();
        const int player = Get(g_before, kCurrentPlayer);
        Line("\"event\":\"turn\",\"turn\":" + std::to_string(turn + 1) + ",\"player\":" + std::to_string(player + 1) + ",\"random\":" + Words(Seed()) + Standings(g_before));
        Say("\nTurn " + std::to_string(turn + 1) + ": " + PlayerName(player));
        SayStandings(g_before);
        return;
    }
    Flush(nullptr, {});
}

void MatchEnding() {
    if (g_open) {
        Flush(nullptr, {});
        Line("\"event\":\"end\",\"mode\":" + std::to_string(g_mode) + Standings(g_before));
        Say("\nThe match is over.");
        SayStandings(g_before);
        Stop();
    }
    g_seenStart = false;
}

bool IsOn() {
    LoadSwitch();
    return g_on;
}
void SetOn(bool on) {
    LoadSwitch();
    g_on = on;
    RuntimeConfigFile::WriteSetting("match_log", "enabled", on ? "true" : "false");
}

void DrawSettings() {
    bool on = IsOn();
    if (ImGui::Checkbox("Write a log of each match", &on)) SetOn(on);
    ImGui::TextUnformatted("Every roll, move, payment, purchase and decision. The logs are in this folder:");
    static const std::string folder = RuntimeConfigFile::PathToUtf8(Folder());
    ImGui::TextUnformatted(folder.c_str());
    ImGui::Separator();
    Replay::DrawSettings();
}

// ---- the wrapped rules ----

namespace {
// Rules that take a square use the current player's own when it is negative.
int Square(uint32_t square) {
    const int asked = static_cast<int>(square);
    if (asked >= 0) return asked;
    const uint32_t player = Memory::Read32(kBoard + kCurrentPlayer);
    return player < static_cast<uint32_t>(kMostPlayers) ? static_cast<int>(Memory::Read32(kBoard + PlayerAt(static_cast<int>(player)) + kPosition)) : -1;
}
int Number(uint32_t value) { return static_cast<int>(value); }
} // namespace

} // namespace MatchLog

using MatchLog::Step, MatchLog::Square, MatchLog::Number;

// Game::GameManager's constructor makes the match and its destructor takes it down.
extern "C" void FS_MatchMade(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800CC63Cu);
    Replay::MatchStarting();
    FsMatchSetup::MatchStarting();       // after the replay, which can bring one
    FsTestPlay::MatchStarting(ctx);      // makes the players of its match
    OnlineMatch::MatchStarting(ctx);     // after the host's setup
    FsModMemory::MatchStarting();        // after both the replay and the online match have set the random numbers
    CustomBoards::MatchStarting(ctx);    // after them all, because they can choose the board
    FsChatter::MatchStarting();
    MatchLog::MatchStarting();
    FsSeats::MatchStarting();
    FsTrades::MatchStarting();
    FsDice::MatchStarting();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00CC63C, FS_MatchMade, "FS_MatchMade");

extern "C" void FS_MatchTakenDown(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800CDF2Cu);
    OnlineMatch::LogEnds();
    MatchLog::MatchEnding();
    Replay::MatchEnding();
    OnlineMatch::MatchEnding();
    FsSeats::MatchEnding();
    FsMatchSetup::MatchEnding();
    FsTestPlay::MatchEnding();
    FsJump::MatchEnding();
    FsChatter::MatchEnding();
    FsModMemory::MatchEnding();
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00CDF2C, FS_MatchTakenDown, "FS_MatchTakenDown");

// Game::GameProgress::exec(): one frame of the match.
extern "C" void FS_MatchFrame(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C35A0u);
    const uint32_t progress = ctx->gpr[3];
    if (!OnlineMatch::BeforeStep(ctx, progress)) return;
    Replay::BeforeStep();
    ctx->gpr[3] = progress;
    FsMods::BeforeStep(ctx);
    FsTestCpu::BeforeFrame();
    FsSeats::BeforeFrame(ctx, progress);
    FsJump::BeforeFrame(ctx, progress);
    ctx->gpr[3] = progress;
    Replay::BeforeFrame(progress);
    FsChatter::BeforeFrame(progress);
    (*next)(ctx);
    OnlineMatch::AfterStep(ctx, progress);
    SharedReplay::AfterStep(ctx, progress);
    MatchLog::Tick(progress);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C35A0, FS_MatchFrame, "FS_MatchFrame");

// Game::GameLog::AddLog(data): every decision passes here, whoever made it.
extern "C" void FS_LogDecision(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800996ACu);
    MatchLog::Decision(ctx->gpr[4]);
    OnlineMatch::Decided(ctx->gpr[4]);
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00996AC, FS_LogDecision, "FS_LogDecision");

// Game::GameProgress::RollDice(wanted, kind): kind 1 while the die spins, 0 for the roll that counts, 2 to stop
extern "C" void FS_LogRoll(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C14B0u);
    const uint32_t progress = ctx->gpr[3];
    const int wanted = Number(ctx->gpr[4]), when = Number(ctx->gpr[5]);
    Step step("roll", {});
    const auto kind = FsDice::BeforeRoll(progress);
    (*next)(ctx);
    ctx->gpr[3] = static_cast<uint32_t>(FsMods::Rolled(progress, wanted, when, Number(ctx->gpr[3])));
    if (when == 0 && wanted <= 0) ctx->gpr[3] = static_cast<uint32_t>(FsJump::Rolled(progress, Number(ctx->gpr[3])));
    if (when == 0) FsDice::Rolled(kind, Number(ctx->gpr[3]));
    step.Add({"value", Number(ctx->gpr[3])});
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C14B0, FS_LogRoll, "FS_LogRoll");

// Game::GameProgress::procMiniGameResult()
extern "C" void FS_LogArcade(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800C1C58u);
    Step step("arcade", {});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00C1C58, FS_LogArcade, "FS_LogArcade");

// Gm::Board: EndTurn()
extern "C" void FS_LogEndTurn(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007EB10u);
    Step step("end_turn", {});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007EB10, FS_LogEndTurn, "FS_LogEndTurn");

// PassPlace(square, bool): each square on the way, the last one included
extern "C" void FS_LogPass(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007ED10u);
    Step step("pass", {{"square", Number(ctx->gpr[4])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007ED10, FS_LogPass, "FS_LogPass");

// BackPlace(): undoes the last PassPlace
extern "C" void FS_LogStepBack(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F614u);
    Step step("step_back", {});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F614, FS_LogStepBack, "FS_LogStepBack");

// Warp(player, square)
extern "C" void FS_LogWarp(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F748u);
    Step step("warp", {{"player", Number(ctx->gpr[4])}, {"square", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F748, FS_LogWarp, "FS_LogWarp");

// BuyShop(square): an unowned one
extern "C" void FS_LogBuyShop(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F760u);
    Step step("buy_shop", {{"square", Square(ctx->gpr[4])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F760, FS_LogBuyShop, "FS_LogBuyShop");

// BuyShop(square, buyer or -1, price): deals between players, auctions and the estate agency
extern "C" void FS_LogShopChangesHands(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007F7F4u);
    Step step("shop_changes_hands", {{"square", Number(ctx->gpr[4])}, {"buyer", Number(ctx->gpr[5])}, {"price", Number(ctx->gpr[6])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007F7F4, FS_LogShopChangesHands, "FS_LogShopChangesHands");

// BuyShop5(square): another player's, for five times its value
extern "C" void FS_LogBuyOut(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FA34u);
    Step step("buy_out", {{"square", Square(ctx->gpr[4])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FA34, FS_LogBuyOut, "FS_LogBuyOut");

// Trade(square, second or -1, square back, second or -1, money)
extern "C" void FS_LogTrade(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FAACu);
    Step step("trade", {{"square", Number(ctx->gpr[4])}, {"second", Number(ctx->gpr[5])}, {"square_back", Number(ctx->gpr[6])},
                        {"second_back", Number(ctx->gpr[7])}, {"money", Number(ctx->gpr[8])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FAAC, FS_LogTrade, "FS_LogTrade");

// Build(square, building, percent of its price, extra)
extern "C" void FS_LogBuild(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FB58u);
    Step step("build", {{"square", Number(ctx->gpr[4])}, {"building", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FB58, FS_LogBuild, "FS_LogBuild");

// Rebuild(square, building)
extern "C" void FS_LogRebuild(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FC28u);
    Step step("rebuild", {{"square", Number(ctx->gpr[4])}, {"building", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FC28, FS_LogRebuild, "FS_LogRebuild");

// SellShop(square): for three quarters of its value
extern "C" void FS_LogSellShop(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FD18u);
    Step step("sell_shop", {{"square", Square(ctx->gpr[4])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FD18, FS_LogSellShop, "FS_LogSellShop");

// SellShop(square, percent of its value, extra)
extern "C" void FS_LogSellShopFor(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FE14u);
    Step step("sell_shop", {{"square", Number(ctx->gpr[4])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FE14, FS_LogSellShopFor, "FS_LogSellShopFor");

// BuyStock(district, amount, percent)
extern "C" void FS_LogBuyStock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FF18u);
    Step step("buy_stock", {{"district", Number(ctx->gpr[4])}, {"amount", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FF18, FS_LogBuyStock, "FS_LogBuyStock");

// SellStock(district, amount, percent)
extern "C" void FS_LogSellStock(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x8007FFF4u);
    Step step("sell_stock", {{"district", Number(ctx->gpr[4])}, {"amount", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF007FFF4, FS_LogSellStock, "FS_LogSellStock");

// Zoushi(square, amount, free)
extern "C" void FS_LogInvest(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80080158u);
    Step step("invest", {{"square", Number(ctx->gpr[4])}, {"amount", Number(ctx->gpr[5])}});
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0080158, FS_LogInvest, "FS_LogInvest");

// DoChanceCard is wrapped in fs_mod_rules.cpp, where mods change what a venture card pays.

// LoadGame(saved): a suspended match, or going back to the start of a turn
extern "C" void FS_LogRestore(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80083CB8u);
    const uint32_t board = ctx->gpr[3];
    const BigSaves::Readable saved(ctx, ctx->gpr[4]);
    ctx->gpr[3] = board;
    ctx->gpr[4] = saved.at();
    Step step("restored", {});
    FsModMemory::Loading();
    (*next)(ctx);
    FsModMemory::Loaded(board == FsGuest::kBoard && static_cast<int32_t>(ctx->gpr[3]) > 0 ? saved.at() : 0);
    CustomBoards::GameLoaded(ctx, board);
    FsDice::Restored();
}
REGISTER_NATIVE_WRAPPER_AS(0xF0083CB8, FS_LogRestore, "FS_LogRestore");
