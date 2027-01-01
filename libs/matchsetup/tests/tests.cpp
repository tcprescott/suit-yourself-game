#include <cstdio>
#include <random>

#include "matchsetup/setup.h"

using namespace matchsetup;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static Setup full() {
    Setup s;
    s.name = "Winter Cup: \"round 1\" # é";
    s.notes = "Best of three.\nBe on time.";
    s.customBoard = CustomBoard{"name:\n  en: A board\nruleSet: Standard\n", {{"a_board", {0x49, 0x34, 0, 0xFF, 1}}, {"b", {7}}, {"c", {1, 2, 3}}}};
    s.target = 25000;
    s.cash = 1500;
    s.bankruptcies = 2;
    s.turnOrder = TurnOrder::AsPicked;
    s.arcade = Arcade::RoundTheBlocks;
    s.computerTrades = false;
    s.vacantPlots = VacantPlots::Half;
    s.speed = 3;
    s.moveSeconds = 45;
    s.extraSeconds = 90;
    s.extraEvery = 6;
    s.tradeOffers = 2;
    s.chat = Chat::None;
    s.mods = {{"salary.luau", "game.on(\"salary\", function(p, v)\n\treturn v * 2 -- twice\nend)\n"}, {"odd.luau", "  -- starts with spaces\r\nlocal a = 1  \n\n\n"}, {"empty", ""}};
    return s;
}

static bool same(const Setup& a, const Setup& b) {
    if (a.mods.size() != b.mods.size() || a.customBoard.has_value() != b.customBoard.has_value()) return false;
    for (std::size_t i = 0; i < a.mods.size(); ++i)
        if (a.mods[i].name != b.mods[i].name || a.mods[i].source != b.mods[i].source) return false;
    if (a.customBoard ? a.customBoard->settings != b.customBoard->settings || a.customBoard->layouts != b.customBoard->layouts : a.board != b.board) return false;
    return a.name == b.name && a.notes == b.notes && a.rules == b.rules && a.target == b.target && a.cash == b.cash && a.bankruptcies == b.bankruptcies &&
           a.turnOrder == b.turnOrder && a.arcade == b.arcade && a.computerTrades == b.computerTrades && a.vacantPlots == b.vacantPlots &&
           a.speed == b.speed && a.moveSeconds == b.moveSeconds && a.extraSeconds == b.extraSeconds && a.extraEvery == b.extraEvery && a.tradeOffers == b.tradeOffers && a.chat == b.chat;
}

static bool comesBack(const Setup& setup) {
    const std::string text = write(setup);
    const ReadResult back = read(text);
    if (!back.setup) std::printf("%s\n%s\n", back.error.c_str(), text.c_str());
    return check(setup).empty() && back.setup && same(setup, *back.setup) && write(*back.setup) == text;
}

static const std::string kHead = "match_setup: 1\nname: Cup\nboard: Alefgard\ntarget: 9000\n";
static std::string errorOf(const std::string& text) { return read(text).error; }

int main() {
    CHECK(comesBack(full()));
    for (int board = 0; board < 18; ++board) {
        Setup s;
        s.name = "yes";    // which YAML could take for a flag
        s.board = board;
        CHECK(comesBack(s));
    }

    // Written by hand, with everything left out that may be.
    const ReadResult least = read(kHead);
    CHECK(least.setup && least.setup->board == 15 && least.setup->target == 9000 && !least.setup->cash && least.setup->mods.empty());
    CHECK(least.setup && least.setup->speed == 1 && least.setup->moveSeconds == 0 && least.setup->computerTrades && least.setup->tradeOffers == 0 && !least.setup->chat);

    // Any text comes back as it was, whatever YAML makes of its ends and line breaks.
    std::mt19937 random(1);
    const std::string letters = "ab \t\n\r:#-|>'\"\\{}[]&*!%@`,?~=0\xC3\xA9";
    for (int i = 0; i < 500; ++i) {
        Setup s = full();
        std::string source;
        for (unsigned n = random() % 30; n > 0; --n) {
            const char c = letters[random() % (letters.size() - 1)];
            source += c == '\xC3' ? std::string("\xC3\xA9") : std::string(1, c);
        }
        s.mods[0].source = s.customBoard->settings = "x" + source;
        s.mods[1].source = source;
        CHECK(comesBack(s));
    }
    // Damaged files are refused or read, but never crash.
    const std::string good = write(full());
    for (int i = 0; i < 4000; ++i) {
        std::string text = good;
        for (unsigned n = 1 + random() % 4; n > 0; --n) {
            const std::size_t at = random() % text.size();
            if (random() % 3 == 0) text.erase(at, 1 + random() % 20);
            else text[at] = static_cast<char>(random() % 2 ? letters[random() % letters.size()] : static_cast<char>(random()));
        }
        const ReadResult result = read(text);
        CHECK(result.setup ? check(*result.setup).empty() : !result.error.empty());
    }

    CHECK(!errorOf("").empty());
    CHECK(!errorOf("hello").empty());
    CHECK(!errorOf("name: Cup").empty());
    CHECK(errorOf("match_setup: 2\nname: Cup").find("another version") != std::string::npos);
    CHECK(errorOf(kHead + "dice: 9").find("\"dice\"") != std::string::npos);
    CHECK(errorOf(kHead + "target: 5").find("twice") != std::string::npos);
    CHECK(!errorOf(kHead + "speed: 4").empty());
    CHECK(!errorOf(kHead + "speed: fast").empty());
    CHECK(!errorOf(kHead + "chat: loud").empty());
    CHECK(!errorOf(kHead + "bankruptcies: 0").empty());
    CHECK(!errorOf(kHead + "move_seconds: -1").empty());
    CHECK(!errorOf(kHead + "turn_seconds: -1").empty());
    CHECK(!errorOf(kHead + "turn_seconds: 3601").empty());
    CHECK(!errorOf(kHead + "extra_seconds: 3601").empty());
    CHECK(!errorOf(kHead + "extra_every: 0").empty());
    CHECK(read(kHead + "turn_seconds: 60").setup->extraSeconds == 120);
    // Files from before there was one time for the whole turn.
    CHECK(read(kHead + "move_seconds: 30").setup->moveSeconds == 120);
    CHECK(read(kHead + "move_seconds: 3600").setup->moveSeconds == 3600);
    CHECK(read(kHead + "turn_seconds: 90").setup->moveSeconds == 90);
    CHECK(!errorOf(kHead + "trade_offers_per_turn: 10").empty());
    CHECK(!errorOf(kHead + "trade_offers_per_turn: -1").empty());
    CHECK(!errorOf(kHead + "ready_cash: 1000000").empty());
    CHECK(!errorOf(kHead + "rules: easy\nvacant_plots: half").empty());
    CHECK(!errorOf("match_setup: 1\nname: Cup\ntarget: 1\nboard: Atlantis").empty());
    CHECK(!errorOf(kHead + "mods:\n  - {name: ../../a.luau, source: x}").empty());
    CHECK(!errorOf(kHead + "mods:\n  - {name: a, source: x}\n  - {name: a, source: y}").empty());
    CHECK(!errorOf(kHead + "notes: &a [*a]").empty());
    CHECK(!errorOf(kHead + "notes: " + std::string(100000, '[')).empty());
    CHECK(!errorOf(std::string(kMostBytes + 1, ' ')).empty());
    const std::string custom = "match_setup: 1\nname: Cup\ntarget: 1\nboard:\n  settings: x\n  layouts: ";
    CHECK(read(custom + "{a: AAAA}").setup.has_value());
    CHECK(!errorOf(custom + "{a: AAA}").empty());
    CHECK(!errorOf(custom + "{a: \"AA*A\"}").empty());
    CHECK(!errorOf(custom + "{..\\a: AAAA}").empty());
    CHECK(!errorOf(custom + "{}").empty());
    const auto layouts = [&](std::size_t count) {
        std::string text = custom + "{";
        for (std::size_t i = 0; i < count; ++i) text += "l" + std::to_string(i) + ": AAAA, ";
        return errorOf(text + "}");
    };
    CHECK(layouts(kMostLayouts).empty());
    CHECK(!layouts(kMostLayouts + 1).empty());

    for (const char* name : {"a.luau", "Salary bonus.luau", "común", "console", "com", "COM10"}) CHECK(isPlainName(name));
    for (const char* name : {"", ".", "..", "a/b", "a\\b", "C:a", "nul", "NUL.luau", "com1", "Lpt9.txt", "a ", "a.", " a", ".hidden", "a\nb", "a?"}) CHECK(!isPlainName(name));

    if (failures == 0) std::printf("all passed\n");
    return failures != 0;
}
