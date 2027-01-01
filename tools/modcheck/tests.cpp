// Scripts with one mistake each, and what the check says about them.
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "fs_mod_check.h"

static int failures = 0;

static ModCheck::Report check(const std::string& source) {
    ModCheck::Check check("my mod.luau", source);
    while (!check.step(5)) {}
    return check.report();
}

static std::string told(const ModCheck::Report& report) {
    std::string all;
    for (const auto& each : report.findings) all += "\n    " + std::string(each.error ? "error" : "hint") + ", line " + std::to_string(each.line) + ": " + each.words;
    return all.empty() ? " nothing" : all;
}

// The script has exactly one problem, at this line, with these words in it.
static void one(bool error, int line, const std::string& words, const std::string& source) {
    const auto report = check(source);
    if (report.findings.size() == 1 && report.findings[0].error == error && report.findings[0].line == line &&
        report.findings[0].words.find(words) != std::string::npos) return;
    ++failures;
    std::printf("FAIL\n%s\n  should have one %s at line %d with \"%s\", but has%s\n", source.c_str(), error ? "error" : "hint", line, words.c_str(), told(report).c_str());
}
static void error(int line, const std::string& words, const std::string& source) { one(true, line, words, source); }
static void hint(int line, const std::string& words, const std::string& source) { one(false, line, words, source); }
static void fine(const std::string& source) {
    const auto report = check(source);
    if (report.findings.empty()) return;
    ++failures;
    std::printf("FAIL\n%s\n  should be fine, but has%s\n", source.c_str(), told(report).c_str());
}

int main() {
    // Syntax, and what refuses a mod.
    error(3, "Expected", "game.on('salary', function(player, amount)\n\treturn amount +\nend)");
    error(1, "Did you mean 'salary'?", "game.on('salery', function(player, amount) return amount end)");
    error(1, "The list on the right", "game.on('zzzzzzzzzz', function() end)");
    error(2, "never ends", "\nwhile true do end");
    // Answers.
    error(1, "has to be a number", "game.on('salary', function(player, amount) return 'much' end)");
    error(2, "true or false", "\ngame.on('can_win', function(player, enough) return 1 end)");
    error(1, "from 1 to 8", "game.on('dice', function(player, kind, number) return number * 2 end)");
    error(1, "doesn't know", "game.on('cpu_character', function(player, name) return 'mraio' end)");
    // Mistakes while it runs.
    error(2, "no value here", "game.on('land', function(player, square, card)\n\treturn square.price * 0 + card\nend)");
    error(1, "no 'csh'. Did you mean 'cash'?", "game.on('salary', function(player, amount) return player.csh end)");
    error(1, "before a match starts", "game.on('start_cash', function(player, amount) return amount + #game.players end)");
    error(1, "never ends", "game.on('salary', function(player, amount) while true do end end)");
    // Each event is tried, also after a mistake in another.
    {
        const auto report = check("game.on('salary', function(player, amount) return 'x' end)\ngame.on('can_win', function(player, enough) return 'x' end)\n"
                                  "game.on('commission', function(player, payment, amount) return amount * 2 end)");
        if (report.findings.size() != 2 || report.findings[0].line != 1 || report.findings[1].line != 2 || report.changes.size() != 1) ++failures, std::printf("FAIL two mistakes:%s\n", told(report).c_str());
    }

    // Hints: these run, but don't do what they should.
    hint(1, "no 'csh'. Did you mean 'cash'?", "game.on('salary', function(player, amount) if amount == 77 then return player.csh end return amount end)");
    hint(1, "Did you mean 'net_worth'?", "game.on('salary', function(who, amount) for _, other in game.players do if amount == 77 and other.networth == 3 then return 5 end end return amount end)");
    hint(1, "Did you mean 'players'?", "game.on('salary', function(player, amount) if amount == 77 then return #game.player end return amount end)");
    hint(1, "with a number", "game.on('salary', function(player, amount) if player == 1 then return 5 end return amount end)");
    hint(1, "with a number", "game.on('shop_price', function(square, price) if square.owner == game.current_player then return 5 end return price end)");
    hint(1, "Did you mean 'venture'?", "game.on('land', function(player, square, card) if square.type == 'ventur' then return 5 end return card end)");
    hint(1, "isn't always player 3", "game.on('shop_price', function(square, price) local owner = game.players[square.owner] return owner and price or 1 end)");
    hint(1, "Add 'return amount'", "game.on('salary', function(player, amount) amount = amount + 5 end)");
    hint(1, "never answers", "game.on('salary', function(player, amount) local more = amount * 2 end)");
    hint(1, "in this order", "game.on('commission', function(player, amount, payment) return payment end)");
    hint(1, "always nil", "game.on('salary', function(player, amount, bonus) return amount end)");
    hint(1, "Use game.random", "game.on('salary', function(player, amount) if amount == 77 then return math.random(6) end return amount end)");
    hint(1, "no 'math.flor'", "game.on('salary', function(player, amount) if amount == 77 then return math.flor(6) end return amount end)");
    hint(1, "called 'amuont'", "game.on('salary', function(player, amount) if amount == 77 then return amuont end return amount end)");
    hint(1, "can't use 'os'", "game.on('salary', function(player, amount) if amount == 77 then return os.time() end return amount end)");
    hint(1, "can't change this directly", "game.on('salary', function(player, amount) if amount == 77 then player.cash = 5 end return amount end)");
    hint(1, "only in turn_begins, audience_chose, land, venture_cash and a card's play", "game.on('salary', function(player, amount) if amount == 77 then game.memory.x = 5 end return amount end)");
    hint(2, "get out of step", "local calls = 0\ngame.on('salary', function(player, amount) calls += 1 return amount end)");
    hint(2, "get out of step", "local seen = {}\ngame.on('salary', function(player, amount) seen[player.index] = true return amount end)");
    hint(2, "get out of step", "local seen = {}\ngame.on('salary', function(player, amount) table.insert(seen, 1) return amount end)");
    hint(2, "get out of step", "calls = 0\ngame.on('salary', function(player, amount) calls = calls + 1 return amount end)");
    hint(0, "no game.on", "local x = 1");
    // Cash and cards.
    hint(0, "may not fit", "game.card(5, {text = string.rep('word ', 30), play = function(player) end})");
    hint(1, "game.give can't be used in salary, only in turn_begins, audience_chose, land, venture_cash and a card's play", "game.on('salary', function(player, amount) if amount == 77 then game.give(player, 5) end return amount end)");
    error(1, "can't be used in this event", "game.on('salary', function(player, amount) game.pay(player, player, 5) return amount end)");
    error(1, "has no 'giv'. Did you mean 'give'?", "game.on('turn_begins', function(player, turn) game.giv(player, 5) end)");
    error(1, "only 1 to 128", "game.card(129, {text = 'x', play = function(player) end})");
    error(2, "no 'csh'. Did you mean 'cash'?", "game.card(5, {text = 'x', play = function(player)\n\tgame.give(player, player.csh)\nend})");
    hint(2, "get out of step", "local times = 0\ngame.card(5, {text = 'x', play = function(player) times += 1 end})");
    hint(1, "with a number", "game.card(5, {text = 'x', play = function(player) if player == 1 then game.give(player, 5) end end})");

    // Nothing to say about these.
    fine("-- What this mod does.\n");
    fine("\xEF\xBB\xBFgame.on('salary', function(player, amount) return amount * 2 end)");
    fine("local function twice(x) return x * 2 end\ngame.on('salary', function(player, amount) return twice(amount) end)");
    fine("local function bonus(player, amount) local all = {} table.insert(all, amount) all[1] += 5 return all[1] end\ngame.on('salary', bonus)");
    fine("game.on('salary', function(player, amount) print(player.index, amount) end)");
    fine("game.on('turn_begins', function(player, turn) game.memory.n = (game.memory.n or 0) + 1 player.memory.t = turn end)");
    fine("game.on('salary', function(p, amount) local best = game.players[1] for i, o in ipairs(game.players) do if o.net_worth > best.net_worth then best = o end end return best == p and amount or 0 end)");
    fine("game.on('turn_begins', function(player, turn) game.give(player, 50) end)");
    fine("game.on('land', function(player, square, card) for _, other in game.players do game.pay(other, player, 5) end end)");
    fine("local function play(player, card) game.memory.n = card + game.give(player, game.random(6) * 10) end\ngame.card(5, {text = 'Roll for cash!', play = play})\ngame.card(6, {text = 'Again!', play = play})");
    // The audience. What it chose is told, so a mistake in there is found too.
    hint(1, "game.ask can't be used in salary", "game.on('salary', function(player, amount) if amount == 77 then game.ask('a', 'b?', {'c', 'd'}) end return amount end)");
    error(2, "no 'csh'. Did you mean 'cash'?", "game.on('turn_begins', function(player, turn) game.ask('who', 'Who?', game.players) end)\ngame.on('audience_chose', function(question, choice, votes) game.give(choice, choice.csh) end)");
    error(1, "needs 2 to 4 choices", "game.on('turn_begins', function(player, turn) game.ask('who', 'Who?', {'You'}) end)");
    error(1, "has no 'asc'. Did you mean 'ask'?", "game.on('turn_begins', function(player, turn) game.asc('who', 'Who?', {'You', 'Me'}) end)");
    fine("game.on('turn_begins', function(player, turn) game.ask('gift', 'How much?', {'10G', '20G'}, 4) end)\n"
         "game.on('audience_chose', function(question, choice, votes) if question == 'gift' and votes > 0 then for _, player in game.players do game.give(player, choice * 10) end end end)");
    fine("local last = ''\ngame.on('open_screen', function(from, to) last = to return to end)");

    // Every field that the hints know is one that the made-up match has.
    std::string fields = "game.on('land', function(player, square, card)\n";
    for (const auto& field : ModCheck::Offered().playerFields) fields += "assert(player." + field + " ~= nil)\n";
    for (const auto& field : ModCheck::Offered().squareFields) fields += "local _ = square." + field + "\n";
    for (const auto& field : ModCheck::Offered().matchFields) fields += "assert(game." + field + " ~= nil)\n";
    fine(fields + "return card end)");

    // However bad a script is, each step stays short, and the check ends.
    const auto repeat = [](const std::string& text, int times) { std::string all; for (int i = 0; i < times; ++i) all += text; return all; };
    std::vector<std::string> hostile = {
        "game.on('land', function(p, s, c) local n = 0 for i = 1, 60000 do n += i end return c end)",
        "game.on('land', function(p, s, c) local t = string.rep('a', 1000000) for i = 1, 40 do t = string.reverse(t) end return c end)",
        "game.on('text', function(id, text) return string.rep('x', 5000000) end)",
        "game.on('salary', function(p, a) local t = {} while true do t[#t + 1] = string.rep('x', 100000) end end)",
        "local x = " + repeat("(", 50000) + "1" + repeat(")", 50000),
        "local x = 1" + repeat("+1", 100000),
        "local x = {}" + repeat(".x", 100000),
        "local x = print" + repeat("()", 100000),
        repeat("if x then ", 20000),
        repeat("do ", 20000) + repeat("end ", 20000),
        "local x = " + repeat("function() return ", 5000) + "1" + repeat(" end", 5000),
        repeat("game.on('salary', function(p, a) return a end) ", 1500),
        std::string(1000, '\0'), "\xff\xfe\xfd", std::string(300000, ' ')};
    std::string names;
    for (int i = 0; i < 20000; ++i) names += "print(name" + std::to_string(i) + ")\n";
    hostile.push_back(names);
    for (const auto& source : hostile) {
        ModCheck::Check check("hostile.luau", source);
        double longest = 0, all = 0;
        for (bool done = false; !done;) {
            const auto start = std::chrono::steady_clock::now();
            done = check.step(3);
            const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            longest = std::max(longest, took);
            all += took;
        }
        const bool good = longest < 250 && all < 3000;
        std::printf("%s %.40s: longest step %.1f ms, all %.0f ms, %zu findings\n", good ? "ok  " : "FAIL", source.c_str(), longest, all, check.report().findings.size());
        failures += !good;
    }
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures != 0;
}
