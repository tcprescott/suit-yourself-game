// See fs_mod_check.h.
#include "fs_mod_check.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "fs_mod_events.h"
#include "scripting/host.h"

namespace ModCheck {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace detail {
using scripting::Player;
using scripting::Square;
using Clock = std::chrono::steady_clock;

const std::vector<std::string> kPlayerFields = {"index", "level", "cash", "suits", "shop_value", "net_worth", "turns", "rank", "playing", "square", "stock"};
const std::vector<std::string> kSquareFields = {"index", "type", "owner", "district", "value", "price", "building"};
const std::vector<std::string> kMatchFields = {"players", "squares", "stock_prices", "current_player", "turn", "target", "rules"};
const std::vector<std::string> kOutsideMatch = {"text", "color", "character_color", "board_target", "board_opponent", "open_screen"};
constexpr int kTurns = 12;
constexpr int kCardLetters = 120;       // as in the game's longest
constexpr double kLongest = 1500;       // milliseconds of asking in all
constexpr int kTries = 4;               // after a mistake it goes on without that event, this often

// A made-up match: four players in different positions, and one square of each type.
struct MadeUpMatch : scripting::GameView {
    struct Person { double level, cash, suits, shopValue, netWorth, turns, rank; };
    static constexpr Person kPeople[4] = {
        {1, 1500, 0, 0, 1500, 0, 4}, {2, 340, 3, 1200, 2100, 9, 3}, {4, 4200, 4, 5200, 12800, 24, 1}, {7, 0, 5, 9000, 9500, 60, 2}};
    static inline const std::vector<std::string> kTypes = {
        "bank", "shop", "shop", "shop", "vacant_plot", "venture", "suit", "change_of_suit", "take_a_break", "boon", "boom",
        "stockbroker", "roll_on", "arcade", "switch", "cannon", "event", "other"};

    static inline const std::vector<std::string> kBuildings = {
        "checkpoint", "circus", "balloonport", "tax_office", "home", "estate_agency", "three_star_shop"};

    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (player < 0 || player > 3) return false;
        const Person& person = kPeople[player];
        const double more = moved[static_cast<std::size_t>(player)];
        const std::map<std::string, double> fields = {
            {"index", player + 1.0}, {"level", person.level}, {"cash", person.cash + more}, {"suits", person.suits},
            {"shop_value", person.shopValue}, {"net_worth", person.netWorth + more}, {"turns", person.turns}, {"rank", person.rank}};
        if (name == "playing") return *out = true, true;
        if (name == "square") return *out = Square{player * 2}, true;
        if (name == "stock") return *out = std::vector<double>{10.0 * player, 0, 5}, true;
        const auto found = fields.find(name);
        if (found == fields.end()) return false;
        *out = found->second;
        return true;
    }
    bool squareField(int square, const std::string& name, scripting::Field* out) override {
        if (square < 0 || square >= static_cast<int>(kTypes.size())) return false;
        const std::string& type = kTypes[static_cast<std::size_t>(square)];
        const bool property = type == "shop" || type == "vacant_plot";
        *out = std::monostate();
        if (name == "index") *out = static_cast<double>(square);
        else if (name == "type") *out = type;
        else if (name == "owner") { if (property && square < 3) *out = static_cast<double>(square); }    // 1, 2, and one is free
        else if (name == "district") { if (property) *out = static_cast<double>((square + 1) / 2); }
        else if (name == "value") { if (property) *out = 200.0 * square; }
        else if (name == "price") { if (property) *out = 40.0 * square; }
        else if (name == "building") { if (type == "vacant_plot") *out = kBuildings[static_cast<std::size_t>(std::max(turn, 0)) % kBuildings.size()]; }    // another one each turn
        else return false;
        return true;
    }

    // Each question finds the players as they were, so that a mod which pays every turn doesn't use up their cash.
    std::array<double, 4> moved{};
    bool addCash(int player, std::int32_t amount) override {
        moved[static_cast<std::size_t>(player)] += amount;
        return true;
    }

    // The audience has voted by the next turn: for another choice each time, and sometimes not at all.
    std::optional<scripting::Question> asked;
    int polls = 0;
    bool ask(const scripting::Question& question) override {
        if (asked) return false;
        asked = question;
        return true;
    }
    bool giveCard(int, int) override { return true; }

    // A match is on once the first turn begins, as in the game.
    int turn = 0;
    bool inMatch = true;
    std::map<std::uint32_t, std::int32_t> kept;
    bool playing() override { return inMatch && turn > 0; }
    bool matchField(const std::string& name, scripting::Field* out) override {
        if (name == "players") *out = std::vector<Player>{{0}, {1}, {2}, {3}};
        else if (name == "squares") {
            std::vector<Square> squares;
            for (int i = 0; i < static_cast<int>(kTypes.size()); ++i) squares.push_back({i});
            *out = squares;
        } else if (name == "stock_prices") *out = std::vector<double>{12, 30, 41};
        else if (name == "current_player") *out = Player{std::max(turn - 1, 0) % 4};
        else if (name == "turn") *out = static_cast<double>(turn);
        else if (name == "target") *out = 10000.0;
        else if (name == "rules") *out = std::string("standard");
        else return false;
        return true;
    }
    std::optional<std::uint64_t> chance(const scripting::Arguments&) override {
        return inMatch ? std::optional(static_cast<std::uint64_t>(turn)) : std::nullopt;
    }
    std::optional<std::int32_t> recall(std::uint32_t key) override {
        const auto found = kept.find(key);
        return found == kept.end() ? std::nullopt : std::optional(found->second);
    }
    bool remember(std::uint32_t key, std::optional<std::int32_t> value) override {
        if (!value) return kept.erase(key), true;
        if (kept.size() >= 382 && !kept.contains(key)) return false;    // as many as in the game
        kept[key] = *value;
        return true;
    }
};

const std::vector<std::string> kCharacters = {
    "mario", "luigi", "peach", "yoshi", "bowser", "toad", "donkey_kong", "wario", "waluigi", "daisy", "birdo", "diddy_kong",
    "bowser_jr", "slime", "princessa", "kiryl", "yangus", "angelo", "platypunk", "bianca", "alena", "carver", "jessica",
    "dragonlord", "stella", "patty", "goodybag", "healslime", "lakitu"};
const std::vector<std::string> kColors = {
    "red", "blue", "yellow", "green", "white", "navy", "lime", "pink", "amber", "orange", "dark_green", "brown", "violet", "purple",
    "light_blue", "crimson"};
const std::vector<std::string> kScreens = {
    "title", "opening", "rule_select", "options", "free_play_board", "board_confirm", "match_settings", "top_menu",
    "data_select", "customize", "item_shop", "collection", "trophies", "records", "results", "history", "venture_cards",
    "character_analysis", "sound_test", "zone_select", "world_map"};

// One question of the game's, and the answers it takes.
struct Question {
    std::string event;
    scripting::Arguments arguments;
    std::variant<std::int32_t, bool, std::string> value;
    std::int32_t low = 0, high = 0;
    const std::vector<std::string>* choices = nullptr;
};

// Notes the questions for an event.
class Questions {
public:
    explicit Questions(std::vector<Question>& out) : out_(out) {}
    void number(const std::string& event, scripting::Arguments arguments, std::int32_t value, std::int32_t low, std::int32_t high) {
        out_.push_back({event, std::move(arguments), value, low, high, nullptr});
    }
    void flag(const std::string& event, scripting::Arguments arguments, bool value) { out_.push_back({event, std::move(arguments), value, 0, 0, nullptr}); }
    void text(const std::string& event, scripting::Arguments arguments, const std::string& value) { out_.push_back({event, std::move(arguments), value, 0, 0, nullptr}); }
    void choice(const std::string& event, scripting::Arguments arguments, const std::string& value, const std::vector<std::string>& choices) {
        out_.push_back({event, std::move(arguments), value, 0, 0, &choices});
    }

private:
    std::vector<Question>& out_;
};

// How the game asks each event: the arguments, and the answers it takes. The ranges are those of the fs_mod_*.cpp files.
const std::map<std::string, std::function<void(Questions&, const std::string&)>>& HowToAsk() {
    static const auto players = [](const auto& ask) { for (int i = 0; i < 4; ++i) ask(Player{i}); };
    static const auto squares = [](const auto& ask) { for (int i = 0; i < static_cast<int>(MadeUpMatch::kTypes.size()); ++i) ask(Square{i}); };
    static const std::map<std::string, std::function<void(Questions&, const std::string&)>> all = {
        {"turn_begins", [](Questions&, const std::string&) {}},    // Impl does it, between the others
        {"audience_chose", [](Questions&, const std::string&) {}},    // the same, after game.ask
        {"can_collect_salary", [](Questions& a, const std::string& e) { players([&](Player p) { a.flag(e, {p}, p.index >= 2); }); }},
        {"salary", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {250, 1430}) a.number(e, {p}, v, 0, 999999); }); }},
        {"land", [](Questions& a, const std::string& e) { players([&](Player p) { squares([&](Square s) { a.number(e, {p, s}, s.index == 16 ? 12 : 0, 0, 128); }); }); }},
        {"start_cash", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {1000, 2000}) a.number(e, {p}, v, 0, 99999); }); }},
        {"can_win", [](Questions& a, const std::string& e) { players([&](Player p) { for (bool v : {false, true}) a.flag(e, {p}, v); }); }},
        {"goes_bankrupt", [](Questions& a, const std::string& e) { players([&](Player p) { a.flag(e, {p}, true); }); }},
        {"dice", [](Questions& a, const std::string& e) { players([&](Player p) { for (const char* k : {"move", "prize"}) for (int v = 1; v <= 8; ++v) a.number(e, {p, std::string(k)}, v, 1, 8); }); }},
        {"shop_price", [](Questions& a, const std::string& e) { for (int i = 1; i < 3; ++i) for (int v : {1, 40, 3000}) a.number(e, {Square{i}}, v, 1, 99999); }},
        {"commission", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {0, 30}) a.number(e, {p, 300.0}, v, 0, 999999); }); }},
        {"dividend", [](Questions& a, const std::string& e) { players([&](Player p) { for (double d : {1.0, 2.0, 3.0}) for (int v : {0, 24}) a.number(e, {p, d, 300.0}, v, 0, 999999); }); }},
        {"stock_limit", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {1, 99}) a.number(e, {p, 2.0}, v, 0, 999); }); }},
        {"plot_price", [](Questions& a, const std::string& e) { for (int v : {-120, 30, 640}) a.number(e, {Square{4}}, v, -999999, 999999); }},
        {"building_setting", [](Questions& a, const std::string& e) { a.number(e, {std::string("three_star_shop_value")}, 1000, 1, 9999); a.number(e, {std::string("three_star_shop_price")}, 200, 1, 9999); }},
        {"district_bonus", [](Questions& a, const std::string& e) { for (const char* k : {"price", "investment"}) for (int shops = 3; shops <= 6; ++shops) for (int owned = 1; owned <= shops; ++owned)
             a.number(e, {std::string(k), double(shops), double(owned)}, 100 * owned, 0, 10000); }},
        {"look", [](Questions& a, const std::string& e) { for (int v : {0, 1}) a.number(e, {std::string("dice_straight")}, v, 0, 1); a.number(e, {std::string("dice_spin")}, 720, 0, 2000); }},
        {"color", [](Questions& a, const std::string& e) { for (const auto& name : kColors) a.text(e, {name}, "#274C92"); }},
        {"character_color", [](Questions& a, const std::string& e) { for (const auto& name : kCharacters) for (int place = 1; place <= 4; ++place) a.choice(e, {name, double(place)}, "red", kColors); }},
        {"venture_card", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v = 1; v <= 128; ++v) a.number(e, {p}, v, 1, 128); }); }},
        {"venture_cash", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {-200, 0, 150}) a.number(e, {p, 12.0}, v, -999999, 999999); }); }},
        {"arcade_prize", [](Questions& a, const std::string& e) { players([&](Player p) {
             for (int v : {-100, 0, 300}) a.number(e, {p, std::string("cash")}, v, -999999, 999999);
             a.number(e, {p, std::string("stocks")}, 5, 0, 99);
             a.number(e, {p, std::string("suit_yourself_cards")}, 1, 0, 9);
             for (int v : {0, 10}) a.number(e, {p, std::string("shop_value_percent")}, v, -90, 200); }); }},
        {"arcade_setting", [](Questions& a, const std::string& e) { players([&](Player p) {
             for (int v : {1, 3}) a.number(e, {p, std::string("memory_block_bowsers")}, v, 0, 5);
             for (const char* k : {"memory_block_cards", "memory_block_stocks", "memory_block_shop_values"}) for (int v : {0, 1, 2}) a.number(e, {p, std::string(k)}, v, 0, 6);
             for (int v : {0, 1}) a.number(e, {p, std::string("memory_block_hint")}, v, 0, 1);
             a.number(e, {p, std::string("round_the_blocks_cash")}, 50, 0, 999999);
             a.number(e, {p, std::string("round_the_blocks_stocks")}, 5, 0, 99);
             a.number(e, {p, std::string("round_the_blocks_sevens")}, 500, 0, 999999);
             for (const char* k : {"cash", "cards", "stocks", "warp", "sevens"}) for (int v : {1, 12}) a.number(e, {p, "round_the_blocks_" + std::string(k) + "_percent"}, v, 0, 100);
             for (const auto& [name, v] : std::vector<std::pair<std::string, int>>{{"coin", 10}, {"three_coins", 30}, {"treasure", 100}}) a.number(e, {p, "dart_of_gold_" + name}, v, 0, 999999);
             a.number(e, {p, std::string("dart_of_gold_stocks")}, 5, 0, 99);
             for (const char* k : {"three_coins", "treasure", "cards", "stocks", "shop_values", "bowser"}) for (int v : {0, 2}) a.number(e, {p, "dart_of_gold_" + std::string(k) + "_fields"}, v, 0, 11);
             a.number(e, {p, std::string("slurpodrome_chest_gold")}, 20, 0, 9999);
             a.number(e, {p, std::string("slurpodrome_prize_per_level")}, 100, 0, 99999); }); }},
        {"cpu_character", [](Questions& a, const std::string& e) { static const auto names = [] { auto all = kCharacters; all.emplace_back("mii"); return all; }(); players([&](Player p) { for (const char* v : {"mario", "mii"}) a.choice(e, {p}, v, names); }); }},
        {"cpu_habit", [](Questions& a, const std::string& e) { players([&](Player p) {
             for (const auto& [name, high] : std::vector<std::pair<std::string, int>>{{"stock_bought_at_once", 999}, {"cash_before_investing", 32000}, {"cash_kept_when_investing", 32000},
                                                                                {"most_invested_at_once", 9999}, {"rebuild_chance", 100}, {"trade_chance", 100}, {"rival_stock_noticed", 999}})
                 a.number(e, {p, name}, 50, 0, high); }); }},
        {"cpu_buy_shop", [](Questions& a, const std::string& e) { players([&](Player p) { for (bool v : {false, true}) a.flag(e, {p, Square{3}}, v); }); }},
        {"cpu_buy_out", [](Questions& a, const std::string& e) { players([&](Player p) { for (bool v : {false, true}) a.flag(e, {p, Square{2}}, v); }); }},
        {"cpu_buy_stock", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {1, 60}) a.number(e, {p, 2.0}, v, 0, 999); }); }},
        {"cpu_invest", [](Questions& a, const std::string& e) { players([&](Player p) { for (int v : {10, 600}) a.number(e, {p, Square{1}}, v, 0, 999); }); }},
        {"text", [](Questions& a, const std::string& e) { int id = 100; for (const char* v : {"", "Yes", "Pick a Venture Card!", "<turnpl> goes to the bank.<n>Well done, 100% of it!"}) a.text(e, {double(id++)}, v); }},
        {"board_target", [](Questions& a, const std::string& e) { for (int b = 1; b <= 18; ++b) for (const char* r : {"standard", "easy"}) a.number(e, {double(b), std::string(r)}, 10000, 1000, 999999); }},
        {"board_opponent", [](Questions& a, const std::string& e) { for (int b = 1; b <= 18; ++b) for (const char* r : {"standard", "easy"}) for (int s = 1; s <= 3; ++s) a.choice(e, {double(b), std::string(r), double(s)}, "mario", kCharacters); }},
        {"open_screen", [](Questions& a, const std::string& e) { for (const auto& to : kScreens) for (const char* from : {"", "top_menu"}) a.choice(e, {std::string(from)}, to, kScreens); }},
    };
    return all;
}


const std::vector<Question>& QuestionsFor(const std::string& event) {
    static const std::map<std::string, std::vector<Question>> all = [] {
        std::map<std::string, std::vector<Question>> made;
        for (const auto& [name, ask] : HowToAsk()) {
            Questions questions(made[name]);
            ask(questions, name);
        }
        return made;
    }();
    static const std::vector<Question> none;
    const auto found = all.find(event);
    return found == all.end() ? none : found->second;
}

std::string InWords(const std::variant<std::int32_t, bool, std::string>& value) {
    if (const auto* number = std::get_if<std::int32_t>(&value)) return std::to_string(*number);
    if (const auto* yes = std::get_if<bool>(&value)) return *yes ? "true" : "false";
    return std::get<std::string>(value);
}

// "player 1, shop square, 40"
std::string InWords(const Question& question) {
    std::string all;
    for (const auto& argument : question.arguments) {
        if (const auto* player = std::get_if<Player>(&argument)) all += "player " + std::to_string(player->index + 1);
        else if (const auto* square = std::get_if<Square>(&argument)) all += MadeUpMatch::kTypes[static_cast<std::size_t>(square->index)] + " square";
        else if (const auto* number = std::get_if<double>(&argument)) all += std::to_string(static_cast<int>(*number));
        else all += std::get<std::string>(argument);
        all += ", ";
    }
    return all + InWords(question.value);
}

bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// Luau's words for the most common mistakes, for people who don't know Luau.
std::string Plainly(const std::string& words, const Question* question) {
    std::string more;
    if (Has(words, "unknown event '")) {
        const auto start = words.find('\'') + 1;
        const std::string name = words.substr(start, words.rfind('\'') - start);
        std::vector<std::string> events;
        for (const auto& event : FsMods::kModEvents) events.emplace_back(event.name);
        const std::string meant = scripting::closest(name, events);
        return "There is no event called '" + name + "'." + (meant.empty() ? " The list on the right has them all." : " Did you mean '" + meant + "'?");
    }
    if (const auto at = words.find(" has no field '"); at != std::string::npos) {
        const std::string what = words.substr(0, at), name = words.substr(at + 15, words.rfind('\'') - at - 15);
        std::vector<std::string> fields = what == "player" ? kPlayerFields : what == "square" ? kSquareFields : kMatchFields;
        if (what == "game") fields.insert(fields.end(), {"on", "random", "memory", "pay", "give", "card", "ask", "give_card", "team_vote"});
        const std::string meant = scripting::closest(name, fields);
        return (what == "game" ? what : "A " + what) + " has no '" + name + "'." + (meant.empty() ? "" : " Did you mean '" + meant + "'?");
    }
    if (question != nullptr) {
        if (words == "must return a number") return "The answer has to be a number.";
        if (words == "must return true or false") return "The answer has to be true or false.";
        if (words == "must return text") return question->choices ? "The answer has to be a name in quotes." : "The answer has to be text.";
        if (words == "returned a number out of range")
            return "The answer is out of range: here it has to be from " + std::to_string(question->low) + " to " + std::to_string(question->high) + ". math.clamp helps.";
        if (words == "returned an unknown name") return "The answer is a name that the game doesn't know.";
    }
    if (Has(words, "ran for too long")) more = "This never ends, or does far too much for one question.";
    else if (Has(words, "attempt to call a nil value")) more = "There is no function of that name.";
    else if (Has(words, "attempt to index nil")) more = "What stands before the dot or bracket is nil: it has no value here.";
    else if (Has(words, "attempt to perform arithmetic") && Has(words, "nil")) more = "Something in this calculation is nil: it has no value here.";
    else if (Has(words, "attempt to compare") && Has(words, "nil")) more = "Something compared here is nil: it has no value.";
    else if (Has(words, "attempt to modify a readonly table")) more = "This can't be changed. A new variable needs 'local' in front.";
    else if (Has(words, "not enough memory")) more = "This table or text keeps growing.";
    else if (Has(words, "no match is being played yet") || Has(words, "only works during a match")) more = "This is asked before a match starts, so the match can't be used here, and the game keeps its own answer.";
    return more.empty() ? words : more + " (" + words + ")";
}
} // namespace detail

using namespace detail;

const scripting::Offer& Offered() {
    static const scripting::Offer offer = [] {
        scripting::Offer made;
        for (const auto& event : FsMods::kModEvents) {
            scripting::Offer::Event each;
            each.name = event.name;
            std::string word;
            for (const char* c = event.arguments;; ++c) {
                if (*c != ',' && *c != ' ' && *c != 0) word += *c;
                else if (!word.empty()) each.arguments.push_back(std::exchange(word, ""));
                if (*c == 0) break;
            }
            each.answers = each.name != "turn_begins" && each.name != "audience_chose";
            each.remembers = std::find(FsMods::kModMemoryEvents.begin(), FsMods::kModMemoryEvents.end(), each.name) != FsMods::kModMemoryEvents.end();
            each.inMatch = std::find(kOutsideMatch.begin(), kOutsideMatch.end(), each.name) == kOutsideMatch.end();
            made.events.push_back(std::move(each));
        }
        made.playerFields = kPlayerFields;
        made.squareFields = kSquareFields;
        made.matchFields = kMatchFields;
        made.squareTypes = MadeUpMatch::kTypes;
        return made;
    }();
    return offer;
}

std::vector<std::string> Unknown() {
    std::vector<std::string> all;
    for (const auto& event : FsMods::kModEvents)
        if (HowToAsk().count(event.name) == 0) all.emplace_back(event.name);
    return all;
}

bool Report::good() const {
    return std::none_of(findings.begin(), findings.end(), [](const auto& finding) { return finding.error; });
}

class Check::Impl {
public:
    Impl(std::string name, std::string source) : name_(std::move(name)), source_(std::move(source)) {}

    bool step(double milliseconds) {
        const auto start = Clock::now();
        const auto since = [&] { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); };
        while (!done_) {
            if (!read_) read();
            else if (!host_) begin();
            else if (next_ < plan_.size()) ask();
            else finish();
            if (since() >= milliseconds) break;
        }
        spent_ += since();
        if (!done_ && spent_ > kLongest) {
            add(0, false, "This mod answers so slowly that only a part of it was tried. It can make the game stutter.");
            finish();
        }
        return done_;
    }
    const Report& report() const { return report_; }

private:
    struct Step {
        int turn;
        const Question* question;    // null: the turn begins, or a card
        int card = 0, player = 0;    // a card that the mod made is played
        bool vote = false;           // or the audience has voted
    };

    void add(int line, bool error, std::string words) {
        for (auto& each : report_.findings) {
            if (each.line != line || each.words != words) continue;
            each.error = each.error || error;    // a hint that turned out to be right
            return;
        }
        report_.findings.push_back({line, error, std::move(words)});
    }

    void read() {
        read_ = true;
        if (source_.size() > scripting::Limits{}.sourceBytes) {
            add(0, true, "The file is too large for a mod.");
            return finish();
        }
        lint_ = scripting::lint(source_, Offered());
        report_.findings = lint_.findings;
        if (!report_.good()) finish();
    }

    // Loads the mod afresh, and plans what to ask it.
    void begin() {
        match_ = {};
        scripting::Limits limits;
        limits.wallMilliseconds = kSlow;
        std::vector<std::string> events;
        for (const auto& event : FsMods::kModEvents) events.emplace_back(event.name);
        host_ = std::make_unique<scripting::Host>(match_, events, limits);
        host_->letRemember({FsMods::kModMemoryEvents.begin(), FsMods::kModMemoryEvents.end()});
        host_->onPrint([this](const std::string&, const std::string& line) { if (report_.printed.size() < 5) report_.printed.push_back(line); });
        logged_ = 0;
        plan_.clear();
        next_ = 0;
        changes_.clear();
        const auto start = Clock::now();
        if (!host_->load(name_, source_)) return said(nullptr, "", start);
        const auto plan = [&](const std::string& event, int turn) {
            if (!host_->handles(event) || without_.count(event) != 0) return;
            for (const auto& question : QuestionsFor(event)) plan_.push_back({turn, &question});
        };
        report_.handled.clear();
        for (const auto& event : events)
            if (host_->handles(event)) report_.handled.push_back(event);
        if (host_->teamVote()) report_.handled.push_back("team_vote");
        for (int card = 1; card <= scripting::kVentureCards; ++card)
            if (const std::string* text = host_->cardText(card)) {
                report_.handled.push_back("card " + std::to_string(card));
                const auto letters = std::count_if(text->begin(), text->end(), [](char c) { return (c & 0xC0) != 0x80; });
                if (letters > kCardLetters) add(0, false, "The text of card " + std::to_string(card) + " has " + std::to_string(letters) + " letters. More than " + std::to_string(kCardLetters) + " may not fit.");
            }
        // What the game asks outside a match, then the start of one, and then some turns with everything else in each.
        for (const auto& event : kOutsideMatch) plan(event, -1);
        plan("start_cash", 0);
        for (int turn = 1; turn <= kTurns; ++turn) {
            if (host_->handles("turn_begins")) plan_.push_back({turn, nullptr});
            if (host_->handles("audience_chose")) plan_.push_back({turn, nullptr, 0, 0, true});
            for (int card = 1; card <= scripting::kVentureCards; ++card)
                if (host_->cardText(card)) plan_.push_back({turn, nullptr, card, (turn + card) % 4});
            for (const auto& event : events)
                if (event != "start_cash" && std::find(kOutsideMatch.begin(), kOutsideMatch.end(), event) == kOutsideMatch.end()) plan(event, turn);
        }
    }

    void ask() {
        const Step& step = plan_[next_++];
        match_.inMatch = step.turn >= 0;
        match_.turn = std::max(step.turn, 0);
        match_.moved = {};
        const auto start = Clock::now();
        if (step.card != 0) {
            host_->playCard(step.card, step.player);
            const double cash = match_.moved[static_cast<std::size_t>(step.player)];
            const std::string card = "card " + std::to_string(step.card);
            auto& [count, first] = changes_[card];
            if (count++ == 0) first = "(player " + std::to_string(step.player + 1) + ") moves " + std::to_string(static_cast<int>(cash)) + "G for the player who drew it";
            return said(nullptr, card, start);
        }
        if (step.vote) {
            const auto asked = std::exchange(match_.asked, std::nullopt);
            if (!asked || without_.count("audience_chose") != 0) return;
            const int poll = match_.polls++;
            const std::size_t chosen = static_cast<std::size_t>(poll) % asked->choices.size();
            const auto* player = std::get_if<Player>(&asked->choices[chosen]);
            host_->tell("audience_chose", {asked->name, player ? scripting::Argument(*player) : scripting::Argument(static_cast<double>(chosen + 1))}, poll % 5 == 4 ? 0 : poll + 1);
            auto& [count, first] = changes_["audience_chose"];
            if (count++ == 0) first = "\"" + asked->text + "\"";
            return said(nullptr, "audience_chose", start);
        }
        if (step.question == nullptr) {
            host_->tell("turn_begins", {Player{(step.turn - 1) % 4}}, step.turn);
            return said(nullptr, "turn_begins", start);
        }
        const Question& q = *step.question;
        std::variant<std::int32_t, bool, std::string> answer;
        if (const auto* number = std::get_if<std::int32_t>(&q.value)) answer = host_->number(q.event, q.arguments, *number, q.low, q.high);
        else if (const auto* yes = std::get_if<bool>(&q.value)) answer = host_->flag(q.event, q.arguments, *yes);
        else if (q.choices) answer = host_->choice(q.event, q.arguments, std::get<std::string>(q.value), *q.choices);
        else answer = host_->text(q.event, q.arguments, std::get<std::string>(q.value), 4000);
        if (answer != q.value) {
            auto& [count, first] = changes_[q.event];
            if (count++ == 0) first = "(" + InWords(q) + ") gives " + InWords(answer);
        }
        said(&q, q.event, start);
    }

    // Takes what the host logged about the last call.
    void said(const Question* question, const std::string& event, Clock::time_point start) {
        if (host_->log().size() == logged_) return;
        const bool slow = std::chrono::duration<double, std::milli>(Clock::now() - start).count() >= kSlow;
        std::string words = host_->log().back();
        logged_ = host_->log().size();
        const bool stillOn = !host_->mods().empty() && host_->mods().front().active;
        // "NAME: switched off: NAME:12: words"
        words.erase(0, std::min(words.size(), name_.size() + 2));
        if (const auto at = words.find(": "); at != std::string::npos) words.erase(0, at + 2);
        int line = 0;
        if (words.compare(0, name_.size() + 1, name_ + ":") == 0) {
            line = std::atoi(words.c_str() + name_.size() + 1);
            const auto at = words.find(": ", name_.size() + 1);
            words = at == std::string::npos ? "" : words.substr(at + 2);
        }
        if (line == 0 && !event.empty())
            if (const auto handler = lint_.handlers.find(event); handler != lint_.handlers.end()) line = handler->second;
        // Slow, but not endless: that depends on the computer.
        if (slow && Has(words, "ran for too long")) add(line, false, "This takes so long that the game would stutter, and may switch the mod off.");
        else {
            words = Plainly(words, question);
            if (question != nullptr && std::string(".?)").find(words.back()) == std::string::npos) words += '.';
            if (question != nullptr) words += " Tried with " + question->event + "(" + InWords(*question) + ").";
            add(line, true, words);
        }
        if (stillOn) {    // it only came too early: skip the rest of this event
            plan_.erase(std::remove_if(plan_.begin() + static_cast<std::ptrdiff_t>(next_), plan_.end(),
                                       [&](const Step& each) { return each.question != nullptr && each.question->event == event; }), plan_.end());
            return;
        }
        // Look for more mistakes without this event, unless the others may need what it does.
        if (event.empty() || event == "turn_begins" || question == nullptr || ++tries_ >= kTries) return finish();
        without_.insert(event);
        const auto changes = changes_;
        host_.reset();
        kept_.insert(changes.begin(), changes.end());
    }

    void finish() {
        done_ = true;
        if (host_ && report_.good() && report_.handled.empty() && !lint_.empty) add(0, false, "This mod has no game.on, game.card or game.team_vote, so it changes nothing.");
        host_.reset();
        changes_.insert(kept_.begin(), kept_.end());
        report_.changes.assign(changes_.begin(), changes_.end());
        // A hint at a line that is wrong anyway says the same, or doesn't matter yet.
        auto& all = report_.findings;
        std::set<int> wrong;
        for (const auto& each : all)
            if (each.error && each.line > 0) wrong.insert(each.line);
        all.erase(std::remove_if(all.begin(), all.end(), [&](const auto& each) { return !each.error && wrong.count(each.line) != 0; }), all.end());
        std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.line < b.line; });
    }

    std::string name_, source_;
    Report report_;
    scripting::Lint lint_;
    MadeUpMatch match_;
    std::unique_ptr<scripting::Host> host_;
    std::vector<Step> plan_;
    std::size_t next_ = 0, logged_ = 0;
    std::map<std::string, std::pair<int, std::string>> changes_, kept_;
    std::set<std::string> without_;
    int tries_ = 0;
    double spent_ = 0;
    bool read_ = false, done_ = false;
};

Check::Check(std::string name, std::string source) : impl_(std::make_unique<Impl>(std::move(name), std::move(source))) {}
Check::~Check() = default;
bool Check::step(double milliseconds) { return impl_->step(milliseconds); }
const Report& Check::report() const { return impl_->report(); }

} // namespace ModCheck
