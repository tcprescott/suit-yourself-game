#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "scripting/host.h"

static int failures = 0;
static void check(bool ok, const std::string& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what.c_str());
}

static std::string read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct FakeGame : scripting::GameView {
    double suits = 4, level = 2;
    bool playerField(int player, const std::string& name, scripting::Field* out) override {
        if (player < 0 || player > 3) return false;
        if (name == "suits") return *out = suits, true;
        if (name == "level") return *out = level, true;
        return false;
    }
    bool squareField(int square, const std::string& name, scripting::Field* out) override {
        if (name == "index") return *out = double(square), true;
        if (name == "type") return *out = std::string("bank"), true;
        if (name == "owner") return *out = std::monostate(), true;
        return false;
    }
};

static const std::vector<std::string> kEvents = {"can_collect_salary", "salary", "land", "dice", "text", "screen", "yes"};

// What the game does: the original rule and amount first, then the scripts.
static int salary(scripting::Host& host, FakeGame& game) {
    if (!host.flag("can_collect_salary", 0, game.suits >= 4)) return 0;
    return host.number("salary", 0, 950, 0, 9999999);
}

int main() {
    const std::filesystem::path root = SCRIPTING_DIR;
    const std::string salaryMod = read(root / "examples/salary.luau");
    const std::string bonusMod = read(root / "examples/level_bonus.luau");
    FakeGame game;

    {
        scripting::Host host(game, kEvents);
        check(salary(host, game) == 950, "no mods");
        check(host.load("salary", salaryMod), "salary mod loads");
        check(salary(host, game) == 1900, "four suits");
        game.suits = 3;
        check(salary(host, game) == 1900, "three suits");
        game.suits = 2;
        check(salary(host, game) == 0, "two suits");
        game.suits = 4;
        check(host.load("bonus", bonusMod), "bonus mod loads");
        check(salary(host, game) == 2000, "mods run in load order");
        check(host.log().empty(), "nothing logged");
    }
    {
        scripting::Host host(game, kEvents);
        check(host.load("bonus", bonusMod) && host.load("salary", salaryMod), "both load");
        check(salary(host, game) == 2100, "reverse load order");
    }
    {
        // New versions of a mod while the others run on.
        const auto doubles = [](const char* factor) { return "local n = 0\ngame.on('salary', function(p, v) n += 1; return v * " + std::string(factor) + " + n end)"; };
        scripting::Host host(game, kEvents);
        check(host.load("b", doubles("2")) && host.load("c", "game.on('salary', function(p, v) return v + 1000 end)"), "both load");
        check(salary(host, game) == 950 * 2 + 1 + 1000, "before the change");
        check(salary(host, game) == 950 * 2 + 2 + 1000, "a mod keeps its own variables");
        check(host.load("b", doubles("3")), "a new version loads");
        check(host.mods().size() == 2 && salary(host, game) == 950 * 3 + 1 + 1000, "it takes the old one's place and starts afresh");
        check(!host.load("b", "game.on("), "a broken version is refused");
        check(host.log().back().rfind("b: refused: b:1: ", 0) == 0, "with its line: " + host.log().back());
        check(salary(host, game) == 950 * 3 + 2 + 1000, "and the last good one runs on");
        check(host.load("b", "game.on('salary', function() return {} end)") && salary(host, game) == 1950, "a failing mod is dropped");
        check(!host.mods()[0].active && host.mods()[0].problem == "must return a number", "and says why");
        check(host.load("b", doubles("1")) && host.mods()[0].active && host.mods()[0].problem.empty(), "mending it switches it on again");
        check(host.load("a", "\xEF\xBB\xBFgame.on('salary', function() return 1 end)"), "a new mod loads, also as UTF-8 with a mark in front");
        host.sort();
        check(host.mods()[0].name == "a" && salary(host, game) == 1 + 1 + 1000, "in the order of the names");
        host.remove("c");
        check(host.mods().size() == 2 && salary(host, game) == 1 + 2, "a mod can go");
        check(host.check("x", "game.on('nothing', print)").rfind("x:1: unknown event", 0) == 0, "check finds a wrong event");
        check(host.check("x", doubles("2")).empty() && host.mods().size() == 2, "check adds nothing");
    }
    {
        std::vector<std::string> lines;
        scripting::Host host(game, kEvents);
        host.onPrint([&](const std::string& name, const std::string& line) { lines.push_back(name + "|" + line); });
        check(host.load("p", "print('loaded', 1, nil)\ngame.on('salary', function(p) print(p.level, 'a\\nb') for i = 1, 1000 do print(string.rep('x', 9999)) end end)"), "a printing mod loads");
        check(lines.size() == 1 && lines[0] == "p|loaded\t1\tnil", "print arrives");
        salary(host, game);
        check(lines.size() == 1 + 21 && lines[1] == "p|2\ta b" && lines[2].size() == 502 && lines.back() == "p|(and more)", "and is limited");
        check(host.check("q", "print('quiet')").empty() && lines.size() == 22, "check prints nothing");
        check(host.load("q", "game.on('salary', function() print(setmetatable({}, {__tostring = function() error('no') end})) end)"), "a mod that fails to print loads");
        salary(host, game);
        check(!host.mods()[1].active, "and is switched off");
    }
    {
        scripting::Host host(game, kEvents);
        check(host.load("strings", R"lua(
            local a, b = string.find("hello world", "o w", 1, true)
            assert(a == 5 and b == 7)
            assert(#("a,b,c"):split(",") == 3)
            assert(select(3, string.find("k=v", "=(%w)")) == "v")
            game.on("salary", function() end))lua"), "string functions still work");
        check(salary(host, game) == 950, "returning nothing keeps the value");
    }

    {
        scripting::Host host(game, kEvents);
        check(host.numberAt("land", 0, 7, 0, 0, 128) == 0, "landing without mods");
        check(host.load("land", R"lua(game.on("land", function(player, square, card)
            assert(square.owner == nil and card == 5)
            if square.type == "bank" then return square.index + player.level end
        end))lua"), "land mod loads");
        check(host.numberAt("land", 0, 7, 5, 0, 128) == 9, "square fields");
        check(host.load("typo", R"lua(game.on("land", function(player, square) return square.nope end))lua"), "typo loads");
        check(host.numberAt("land", 0, 7, 5, 0, 128) == 9 && host.log().size() == 1, "unknown square field");
        check(host.mods().size() == 2 && host.mods()[0].active && !host.mods()[1].active, "mod list");
    }

    {
        scripting::Host host(game, kEvents);
        check(host.load("double.luau", salaryMod), "double loads");
        check(host.load("label", R"lua(game.on("salary", function(player, amount)
            return amount - 100, "<n>\xffTax \u{E9}\n" .. string.rep("x", 300) end))lua"), "label loads");
        check(host.load("same", R"lua(game.on("salary", function(p, amount) return amount, "Nothing" end))lua"), "same loads");
        check(host.load("odd", R"lua(game.on("salary", function(p, amount) return amount + 1, {} end))lua"), "odd loads");
        std::vector<scripting::Change> changes;
        check(host.number("salary", 0, 500, 0, 9999, &changes) == 901, "labelled salary");
        check(changes.size() == 3 && changes[0].amount == 500 && changes[1].amount == -100 && changes[2].amount == 1, "changes add up");
        check(changes[0].label == "Double pay" && changes[2].label == "odd", "labels");
        check(changes[1].label == "nTax \u00E9" + std::string(14, 'x'), "label is plain and short: " + changes[1].label);
    }

    // The examples are tried by tools/modcheck, which asks them everything that the game asks.

    // Any arguments, text and choices.
    {
        using scripting::Square;
        const std::vector<std::string> screens = {"title", "options"};
        auto with = [&](const std::string& source, auto test) {
            scripting::Host host(game, kEvents);
            check(host.load("mod", source), "loads: " + source);
            test(host);
        };
        with("game.on('dice', function(name, n, square, value) return #name + n + square.index + value end)", [&](auto& host) {
            check(host.handles("dice") && !host.handles("text"), "handles");
            check(host.number("dice", {std::string("abc"), 10.0, Square{100}}, 1000, 0, 9999) == 1113, "mixed arguments");
        });
        with("game.on('text', function(id, text) return text:gsub('a', 'bb') end)", [&](auto& host) {
            check(host.text("text", {1.0}, "banana", 9) == "bbbnbbnbb", "text");
            check(host.text("text", {1.0}, "aaaaa", 9) == "aaaaa" && host.log().size() == 1 && !host.handles("text"), "text too long");
        });
        with("game.on('text', function(id, text) return 'a\\0b' end)", [&](auto& host) {
            check(host.text("text", {1.0}, "x", 9) == "x" && host.log().size() == 1, "zero byte");
        });
        with("game.on('text', function(id, text) return 5 end)", [&](auto& host) {
            check(host.text("text", {1.0}, "x", 9) == "x" && host.log().size() == 1, "number for text");
        });
        with("game.on('screen', function(screen) if screen == 'title' then return 'options' end return 'nope' end)", [&](auto& host) {
            check(host.choice("screen", {}, "title", screens) == "options", "choice");
            check(host.choice("screen", {}, "options", screens) == "options" && host.log().size() == 1, "unknown choice");
        });
        with("game.on('yes', function(player, square, yes) return not yes end)", [&](auto& host) {
            check(!host.flag("yes", {scripting::Player{0}, Square{3}}, true), "flag with arguments");
        });
        with("game.on('text', function(id, text) while true do text ..= text end end)", [&](auto& host) {
            check(host.text("text", {1.0}, "x", 9) == "x" && host.log().size() == 1, "endless text");
        });
    }

    // Every hostile script must be refused or switched off, must not change the
    // salary, and must not disturb a good mod loaded after it.
    int hostile = 0;
    auto contain = [&](const std::string& name, const std::string& source) {
        ++hostile;
        scripting::Host host(game, kEvents);
        host.load(name, source);
        check(salary(host, game) == 950, name + " changed the salary");
        check(host.log().size() == 1, name + " was not stopped");
        host.load("salary", salaryMod);
        check(salary(host, game) == 1900, name + " disturbed another mod");
    };
    for (const auto& entry : std::filesystem::directory_iterator(root / "tests/hostile"))
        contain(entry.path().filename().string(), read(entry.path()));
    contain("bytecode", std::string("\x06\x03\x00\x01\x02", 5));
    contain("too_big", std::string(300000, ' '));
    contain("deep_nesting", "return " + std::string(100000, '(') + "1" + std::string(100000, ')'));

    std::printf("%d hostile scripts, %d failures\n", hostile, failures);
    return failures != 0;
}
