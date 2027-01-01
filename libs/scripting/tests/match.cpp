// The whole match as scripts see it: every player and square, chance, and what mods keep for the match.
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "scripting/host.h"

using scripting::Player;
using scripting::Square;

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}

struct FakeMatch : scripting::GameView {
    bool on = true;
    std::uint64_t seed = 7;
    std::size_t room = 3;
    std::map<std::uint32_t, std::int32_t> kept;
    std::vector<int> cash = {1000, 50, -20, 999900};
    int out = -1;       // who is no longer in the match
    std::optional<scripting::Question> asked;
    std::vector<std::pair<int, int>> cards;
    bool ask(const scripting::Question& question) override { return !asked && (asked = question, true); }
    bool giveCard(int player, int card) override { return cards.emplace_back(player, card), true; }

    bool addCash(int player, std::int32_t amount) override { return cash[static_cast<std::size_t>(player)] += amount, true; }
    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (name == "index") return *out = player + 1.0, true;
        if (name == "net_worth") return *out = 1000.0 * (player + 1), true;
        if (name == "square") return *out = Square{player}, true;
        if (name == "playing") return *out = player != this->out, true;
        if (name == "cash") return *out = double(cash[static_cast<std::size_t>(player)]), true;
        return false;
    }
    bool squareField(int square, const std::string& name, scripting::Field* out) override {
        if (name == "index") return *out = double(square), true;
        return false;
    }
    bool playing() override { return on; }
    bool matchField(const std::string& name, scripting::Field* out) override {
        if (name == "players") return *out = std::vector<Player>{{0}, {1}, {3}}, true;
        if (name == "squares") return *out = std::vector<Square>{{0}, {1}}, true;
        if (name == "stock_prices") return *out = std::vector<double>{10, 20}, true;
        if (name == "turn") return *out = 5.0, true;
        return false;
    }
    std::optional<std::uint64_t> chance(const scripting::Arguments&) override { return on ? std::optional(seed) : std::nullopt; }
    std::optional<std::int32_t> recall(std::uint32_t key) override {
        const auto found = kept.find(key);
        return found == kept.end() ? std::nullopt : std::optional(found->second);
    }
    bool remember(std::uint32_t key, std::optional<std::int32_t> value) override {
        if (!value) return kept.erase(key), true;
        if (kept.size() >= room && !kept.contains(key)) return false;
        kept[key] = *value;
        return true;
    }
};

struct Host : scripting::Host {
    explicit Host(FakeMatch& match) : scripting::Host(match, {"salary", "turn_begins"}) { letRemember({"turn_begins"}); }
};

int main() {
    const auto salary = [](scripting::Host& host, int player = 0, int amount = 500) { return host.number("salary", player, amount, -999999, 999999); };
    const auto gives = [&](const std::string& expression, int answer) {
        FakeMatch match;
        Host host(match);
        check(host.load("m", "game.on('salary', function(player, amount) return " + expression + " end)"), "loads: " + expression);
        const int got = salary(host);
        check(got == answer && host.log().empty(), expression + " gives " + std::to_string(got) + (host.log().empty() ? "" : ", " + host.log().back()));
    };
    gives("#game.players", 3);
    gives("game.players[3].index", 4);
    gives("game.players[3].net_worth", 4000);
    gives("game.squares[2].index", 1);
    gives("game.stock_prices[2]", 20);
    gives("game.turn", 5);
    gives("player == game.players[1] and player ~= game.players[2] and 1 or 0", 1);
    gives("player.square == game.squares[1] and 1 or 0", 1);
    gives("player.playing and 1 or 0", 1);
    gives("game.random(6, 6)", 6);
    gives("game.memory.nothing == nil and player.memory.nothing == nil and 1 or 0", 1);
    // A list is the script's own, so it can be sorted.
    gives("(function() local all = game.players table.sort(all, function(a, b) return a.net_worth > b.net_worth end) return all[1].index end)()", 4);

    // Refused, with the reason.
    const auto fails = [&](const std::string& body, const std::string& why, bool on = true) {
        FakeMatch match;
        match.on = on;
        Host host(match);
        host.load("m", "game.on('salary', function(player, amount) " + body + " end)");
        check(salary(host) == 500 && host.log().size() == 1 && host.log()[0].find(why) != std::string::npos,
              body + " should say '" + why + "', not '" + (host.log().empty() ? "" : host.log()[0]) + "'");
        check(match.kept.empty(), body + " keeps nothing");
    };
    fails("return game.nothing", "game has no field 'nothing'");
    fails("return #game.players", "no match is being played", false);
    fails("return game.random(6)", "only works during a match", false);
    fails("return game.random(6, 1)", "lower number first");
    fails("return game.random(1.5)", "whole number");
    fails("return game.random(0/0)", "whole number");
    fails("return game.random(1e300)", "whole number");
    fails("return game.random()", "number expected");
    fails("game.memory.x = 1", "can't be changed in this event");
    fails("return game.memory[string.rep('x', 41)]", "at most 40 letters");
    fails("while true do local all = game.squares end", "ran for too long");
    fails("while true do game.random(6) end", "ran for too long");
    fails("setmetatable(game, {})", "");
    fails("getmetatable(game).__index = nil", "");
    fails("game.players = {}", "readonly");
    {
        FakeMatch match;
        Host host(match);
        check(!host.load("m", "print(game.turn)") && !host.load("m", "print(game.random(6))") && !host.load("m", "game.memory.x = 1") &&
                  !host.load("m", "print(game.memory.x)"), "nothing of a match while loading");
    }

    // The game asks some rules before a match too: such a question keeps its answer, and the mod stays on.
    for (const char* expression : {"game.random(3, 3)", "#game.players", "#game.players + (game.memory.x or 0)"}) {
        FakeMatch match;
        match.on = false;
        Host host(match);
        host.load("m", std::string("game.on('salary', function(player, amount) return ") + expression + " end)");
        check(salary(host) == 500 && salary(host) == 500 && host.log().size() == 1, std::string(expression) + " waits for the match, and says so once");
        match.on = true;
        check(salary(host) == 3 && host.mods()[0].active, std::string(expression) + " works once the match is there");
    }
    // Only that is excused, not what goes wrong after it.
    for (const char* body : {"pcall(game.random, 6) error('no')", "pcall(game.random, 6) while true do end", "pcall(game.random, 6) return 'x'",
                             "error('no match is being played yet')"}) {
        FakeMatch match;
        match.on = false;
        Host host(match);
        host.load("m", std::string("game.on('salary', function(player, amount) ") + body + " end)");
        check(salary(host) == 500 && !host.mods()[0].active, std::string(body) + " switches the mod off");
    }

    // Chance: the same question gives the same numbers, in any order and however often. Anything else gives others.
    {
        const std::string source = "game.on('salary', function(player, amount) return game.random(1000000) - 500000 end)";
        FakeMatch match;
        Host one(match), two(match);
        one.load("m", source);
        two.load("m", source);
        const int first = salary(one, 0);
        salary(one, 1);
        salary(one, 0);
        check(salary(two, 0) == first && salary(one, 0) == first, "the same question brings the same number");
        check(first == 86721, "chance must not change between versions, or saved matches do: " + std::to_string(first));
        std::set<int> seen = {first, salary(one, 1), salary(one, 0, 501)};
        match.seed = 8;
        seen.insert(salary(one, 0));
        two.load("n", source);
        seen.insert(two.number("salary", {Player{0}}, 500, -999999, 999999));
        check(seen.size() == 5, "another player, amount, turn or mod brings another number");
    }
    {
        FakeMatch match;
        Host host(match);
        host.load("m", "game.on('salary', function(player, amount) return game.random(6) * 10 + game.random(6) end)");
        std::map<int, int> count;
        int doubles = 0;
        for (match.seed = 0; match.seed < 6000; ++match.seed) {
            const int both = salary(host);
            ++count[both / 10];
            doubles += both / 10 == both % 10;
        }
        check(count.size() == 6 && count.begin()->first == 1, "a die has six sides");
        for (const auto& [side, times] : count) check(times > 850 && times < 1150, "and is fair: " + std::to_string(side) + " came " + std::to_string(times) + " times");
        check(doubles > 850 && doubles < 1150, "the second number doesn't follow from the first");
        host.load("m", "game.on('salary', function() local n = game.random(-2147483648, 2147483647) assert(n >= -2147483648 and n <= 2147483647) return 1 end)");
        check(salary(host) == 1 && host.log().empty(), "the widest range");
    }

    // Memory
    {
        FakeMatch match;
        Host host(match);
        const std::string counts = "game.on('turn_begins', function(player, turn) game.memory.n = (game.memory.n or 0) + 1 player.memory.n = turn end)\n"
                                   "game.on('salary', function(player) return game.memory.n * 100 + (player.memory.n or 0) end)";
        check(host.load("a", counts), "counting mod loads");
        host.tell("turn_begins", {Player{0}}, 1);
        host.tell("turn_begins", {Player{1}}, 2);
        check(salary(host, 0) == 201 && salary(host, 1) == 202 && match.kept.size() == 3, "the match and each player have their own");
        const auto before = match.kept;
        host.tell("turn_begins", {Player{0}}, 3);
        match.kept = before;
        host.load("a", counts);
        host.tell("turn_begins", {Player{0}}, 3);
        check(salary(host, 0) == 303 && host.log().empty(), "going back a turn, or a new version of the mod, changes nothing");
        host.load("b", "game.on('turn_begins', function() assert(game.memory.n == nil) game.memory.n = 1 end)");
        host.tell("turn_begins", {Player{0}}, 4);
        check(!host.mods()[1].active && host.mods()[1].problem.find("no room left") != std::string::npos, "each mod has its own, until the room is used up");
        host.load("a", "game.on('turn_begins', function(player) player.memory.n = nil return 'answers count for nothing' end)");
        host.tell("turn_begins", {Player{0}}, 5);
        check(match.kept.size() == 2 && host.mods()[0].active, "nil forgets");
        for (const char* value : {"1.5", "'1'", "true", "{}", "3e9", "player"}) {
            host.load("a", std::string("game.on('turn_begins', function(player) game.memory.n = ") + value + " end)");
            host.tell("turn_begins", {Player{0}}, 6);
            check(!host.mods()[0].active, std::string("memory takes whole numbers only, not ") + value);
        }
        // A handler that was let in keeps no right to write for later.
        host.load("a", "local kept\ngame.on('turn_begins', function(player) kept = player.memory end)\ngame.on('salary', function() kept.n = 5 end)");
        host.tell("turn_begins", {Player{0}}, 7);
        salary(host);
        check(!host.mods()[0].active, "memory that a script held on to is closed again");
    }

    // Cash
    {
        const auto moves = [&](const std::string& call, int returns, std::vector<int> after, int out = -1) {
            FakeMatch match;
            match.out = out;
            Host host(match);
            host.load("m", "game.on('turn_begins', function(p1) local p2, p4 = game.players[2], game.players[3]\n"
                           "game.memory.got = " + call + " end)\ngame.on('salary', function() return game.memory.got end)");
            host.tell("turn_begins", {Player{0}}, 1);
            const int got = salary(host);
            check(got == returns && match.cash == after && host.log().empty(), call + " gives " + std::to_string(got) + (host.log().empty() ? "" : ", " + host.log().back()));
        };
        moves("game.give(p1, 300)", 300, {1300, 50, -20, 999900});
        moves("game.give(p1, 99.9)", 99, {1099, 50, -20, 999900});
        moves("game.give(p1, -300)", -300, {700, 50, -20, 999900});
        moves("game.give(p2, -300)", -50, {1000, 0, -20, 999900});
        moves("game.give(p4, 300)", 99, {1000, 50, -20, 999999});
        moves("game.pay(p1, p2, 300)", 300, {700, 350, -20, 999900});
        moves("game.pay(p2, p1, 300)", 50, {1050, 0, -20, 999900});
        moves("game.pay(p1, p4, 300)", 99, {901, 50, -20, 999999});
        moves("game.pay(p1, p1, 300)", 0, {1000, 50, -20, 999900});
        moves("game.pay(p1, p2, 0)", 0, {1000, 50, -20, 999900});
        moves("game.pay(p1, p2, 300)", 0, {1000, 50, -20, 999900}, 1);
        moves("game.pay(p1, p2, 600) + game.pay(p1, p2, 600)", 1000, {0, 1050, -20, 999900});
        moves("game.give(p1, -400) + p1.cash", 200, {600, 50, -20, 999900});
        // Someone who owes money can be given some, and has none to give.
        FakeMatch match;
        Host host(match);
        host.load("m", "game.on('turn_begins', function(player) game.give(player, -10) game.give(player, 5) end)");
        host.tell("turn_begins", {Player{2}}, 1);
        check(match.cash[2] == -15 && host.log().empty(), "owing cash");
    }
    fails("game.give(player, 5)", "game.give can't be used in this event");
    fails("game.pay(player, player, 5)", "game.pay can't be used in this event");
    fails("game.give(player, 5)", "no match is being played", false);
    for (const auto& [call, why] : std::vector<std::pair<std::string, std::string>>{
             {"game.pay(player, player, -5)", "from 0 up"}, {"game.give(player, 0/0)", "no amount of cash"}, {"game.give(player, 1e9)", "no amount of cash"},
             {"game.give(player, '5')", "number expected"}, {"game.give(1, 5)", "Player expected"}, {"game.give(player)", "number expected"},
             {"while true do game.give(player, 1) end", "ran for too long"}}) {
        FakeMatch match;
        Host host(match);
        host.load("m", "game.on('turn_begins', function(player) " + call + " end)");
        host.tell("turn_begins", {Player{0}}, 1);
        check(!host.mods()[0].active && host.mods()[0].problem.find(why) != std::string::npos, call + " should say '" + why + "', not '" + host.mods()[0].problem + "'");
    }

    // The audience
    {
        FakeMatch match;
        Host host(match);
        host.load("m", "game.on('turn_begins', function(p1, turn)\n"
                       "local first, again = game.ask('luck', 'Who is lucky?', {game.players[3], 'Nobody'}, 6), game.ask('more', 'More?', {'Yes', 'No'})\n"
                       "game.memory.a = first and not again and 1 or 0\n"
                       "game.memory.b = game.give_card(p1, 12) and 1 or 0 end)");
        host.tell("turn_begins", {Player{0}}, 1);
        check(host.log().empty() && match.kept.size() == 2 && match.kept.begin()->second == 1 && match.kept.rbegin()->second == 1, "one question at a time, and a card");
        check(match.asked && match.asked->name == "luck" && match.asked->text == "Who is lucky?" && match.asked->turns == 6 && match.asked->choices.size() == 2 &&
                  std::get<Player>(match.asked->choices[0]).index == 3 && std::get<std::string>(match.asked->choices[1]) == "Nobody", "the question arrives");
        check(match.cards == std::vector<std::pair<int, int>>{{0, 12}}, "the card is for the player");
        match.out = 0;
        host.tell("turn_begins", {Player{0}}, 2);
        check(match.cards.size() == 1, "no card for a player who is out");
    }
    fails("game.ask('a', 'b', {'c', 'd'})", "game.ask can't be used in this event");
    fails("game.give_card(player, 5)", "game.give_card can't be used in this event");
    for (const auto& [call, why] : std::vector<std::pair<std::string, std::string>>{
             {"game.ask('a', 'b', {'c'})", "2 to 4 choices"}, {"game.ask('a', 'b', {1, 2, 3, 4, 5})", "2 to 4 choices"}, {"game.ask('a', 'b', {1, 2})", "a choice has to be text"},
             {"game.ask('', 'b', {'c', 'd'})", "the name of a question has 1 to 24"}, {"game.ask('a', string.rep('b', 101), {'c', 'd'})", "a question has 1 to 100"},
             {"game.ask('a', 'b\\nc', {'c', 'd'})", "one line"}, {"game.ask('a', 'b', {'c', 'd'}, 41)", "1 to 40 turns"}, {"game.ask('a', 'b', {'c', 'd'}, 0)", "1 to 40 turns"},
             {"game.ask('a', 'b', {player.square, 'd'})", "Player expected"}, {"game.ask('a', 'b')", "table expected"},
             {"game.give_card(player, 129)", "no card 129"}, {"game.give_card(1, 5)", "Player expected"}}) {
        FakeMatch match;
        Host host(match);
        host.load("m", "game.on('turn_begins', function(player) " + call + " end)");
        host.tell("turn_begins", {Player{0}}, 1);
        check(!host.mods()[0].active && !match.asked && host.mods()[0].problem.find(why) != std::string::npos, call + " should say '" + why + "', not '" + host.mods()[0].problem + "'");
    }

    // Venture cards
    {
        FakeMatch match;
        Host host(match);
        check(host.load("a", "game.card(5, {text = 'Take 100G!', play = function(player, card) game.give(player, 100 + card) game.memory.x = 1 end})\n"
                             "game.card(6, {text = 'From a', play = function(player) game.give(player, 1) end})"), "cards load");
        check(host.load("b", "game.card(6, {text = 'From b', play = function(player) game.give(player, 2) end})\n"
                             "game.card(7, {text = 'Oops', play = function(player) game.give(player, 3) error('no') end})"), "more cards load");
        check(host.cardText(5) && *host.cardText(5) == "Take 100G!" && *host.cardText(6) == "From b" && !host.cardText(8), "the last mod's card counts");
        check(!host.playCard(8, 0) && match.cash[0] == 1000, "other cards are the game's");
        check(host.playCard(5, 0) && match.cash[0] == 1105 && match.kept.size() == 1, "a card gives cash and may use memory");
        check(host.playCard(6, 1) && match.cash[1] == 52, "the player who drew it");
        check(host.playCard(7, 0) && !host.mods()[1].active && host.mods()[0].active, "a card that fails switches its mod off");
        check(*host.cardText(6) == "From a" && !host.cardText(7), "and its cards are gone");
        salary(host);
        host.load("c", "game.card(9, {text = 'x', play = function() game.memory.n = game.random(1000000) end})\ngame.card(10, {text = 'x', play = function() game.memory.m = game.random(1000000) end})");
        host.playCard(9, 0);
        host.playCard(10, 0);
        std::set<int> drawn;
        for (const auto& [key, value] : match.kept) drawn.insert(value);
        check(drawn.size() == 3 && host.log().size() == 1, "each card has chances of its own");
    }
    for (const auto& [source, why] : std::vector<std::pair<std::string, std::string>>{
             {"game.card(0, {text = 'x', play = print})", "only 1 to 128"}, {"game.card(129, {text = 'x', play = print})", "only 1 to 128"},
             {"game.card(1.5, {text = 'x', play = print})", "whole number"}, {"game.card(1, {play = print})", "needs text"},
             {"game.card(1, {text = 5, play = print})", "needs text"}, {"game.card(1, {text = '', play = print})", "1 to 200 letters"},
             {"game.card(1, {text = string.rep('x', 201), play = print})", "1 to 200 letters"}, {"game.card(1, {text = 'x'})", "needs play"},
             {"game.card(1, {text = 'a\\0b', play = print})", "zero byte"}, {"game.card(1, {text = 'x', play = print, picture = 1})", "only text and play"},
             {"game.card(1, {text = 'x', play = print}) game.card(1, {text = 'y', play = print})", "twice"}, {"game.card(1)", "table expected"}}) {
        FakeMatch match;
        Host host(match);
        const std::string problem = host.check("m", source);
        check(problem.find(why) != std::string::npos, source + " should say '" + why + "', not '" + problem + "'");
    }
    // Two PCs of an online match agree again on which mods are on.
    {
        FakeMatch match;
        Host one(match), other(match);
        for (Host* host : {&one, &other}) {
            host->load("a", "game.on('salary', function(player, amount) assert(player.net_worth ~= 2000) return amount + 1 end)");
            host->load("b", "game.on('salary', function(player, amount) return amount + 10 end)");
        }
        salary(other, 1);
        check(one.switchedOff() == 0 && other.switchedOff() == 1 && salary(other) == 510, "one PC's mod is off");
        other.switchOff(one.switchedOff());
        check(salary(other) == 511 && other.mods()[0].problem.empty(), "it goes on as elsewhere");
        one.switchOff(2);
        check(salary(one) == 501 && !one.mods()[1].active && !one.mods()[1].problem.empty(), "or off");
    }
    fails("game.card(1, {text = 'x', play = print})", "only works while the mod is loading");

    std::printf("%d failures\n", failures);
    return failures != 0;
}
