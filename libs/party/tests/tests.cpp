// The reader for what phones send, and the check of names.
#include <cstdio>
#include <random>
#include <string>

#include "party/message.h"
#include "party/name.h"
#include "party/qr.h"
#include "party/team.h"

using namespace party;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

static void messages() {
    const auto good = readMessage(" { \"t\" : \"pick\", \"id\":12,\"pick\":-3, \"x\":\"a\\n\\u00e9\\ud83c\\udfb2\\\"\" } ");
    CHECK(good && good->text("t") == "pick" && good->number("id") == 12 && good->number("pick") == -3);
    CHECK(good && good->text("x") == "a\n\xC3\xA9\xF0\x9F\x8E\xB2\"" && good->number("none", 7) == 7);
    CHECK(readMessage("{}"));
    for (const char* bad : {"", "{", "}", "[]", "1", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{\"a\":1}x", "{\"a\":{}}", "{\"a\":[1]}", "{\"a\":true}", "{\"a\":1.5}",
                            "{\"a\":1e3}", "{\"a\":01}", "{\"a\":1234567890}", "{\"a\":-}", "{\"a\":1,\"a\":2}", "{\"a\":\"\\x\"}", "{\"a\":\"\\ud800\"}",
                            "{\"a\":\"\\udc00\"}", "{\"a\":\"\\u12\"}", "{\"a\":\"\n\"}", "{\"a\":\"\xFF\"}", "{\"a\":\"\xC0\x80\"}", "{\"a\":\"\xED\xA0\x80\"}", "{\"a\":\"b"})
        CHECK(!readMessage(bad));
    std::string many = "{";
    for (int i = 0; i < 17; ++i) many += (i ? "," : "") + std::string("\"k") + std::to_string(i) + "\":1";
    CHECK(!readMessage(many + "}"));
    CHECK(quote("a\"\\\n\x01\xFF\xC3\xA9") == "\"a\\\"\\\\\\n\xC3\xA9\"");
    // Anything at all may arrive. It must be read or refused, never more.
    std::mt19937 random(1);
    const std::string letters = "{}\":,\\u0123d-ab \xC3\xA9\xF0";
    for (int i = 0; i < 200000; ++i) {
        std::string text = "{\"a\":";
        for (unsigned n = random() % 20; n > 0; --n) text += letters[random() % letters.size()];
        readMessage(text);
    }
}

static void names() {
    const auto is = [](const char* text, NameProblem problem) { return checkName(text).problem == problem && (problem == NameProblem::None) == !checkName(text).text.empty(); };
    CHECK(checkName("  Tom   B ").text == u"Tom B" && checkName("O\xE2\x80\x99Neil").text == u"O'Neil");
    CHECK(checkName("Ren\xC3\xA9" "e").text == u"Ren\u00e9e" && checkName("\xC5\x93uf").text == u"\u0153uf" && checkName("Gro\xC3\x9F").text == u"Gro\u00df");
    CHECK(is("ABCDEFGHIJ", NameProblem::None) && is(" ABCDEFGHIJ ", NameProblem::None) && is("ABCDEFGHIJK", NameProblem::Long) && is(std::string(5000, 'a').c_str(), NameProblem::Long));
    for (const char* blank : {"", " ", "     ", "...", "'-'"}) CHECK(is(blank, NameProblem::Empty));
    for (const char* bad : {"\xF0\x9F\x98\x80", "Tom\xF0\x9F\x8E\xB2", "\xD0\x90\xD0\xBD\xD1\x8F", "\xCE\x91", "\xE3\x82\x86", "\xE5\xB1\xB1", "\xD7\x90", "\xD8\xA7", "\xC3\x85sa", "S\xC3\xB8ren",
                            "Jo\xC3\xA3o", "Rene\xCC\x81", "a\nb", "a\tb", "\x01", "a\x7F", "\xC2\x85", "a\xC2\xA0" "b", "\xE2\x80\x8B" "a", "\xE2\x80\xAE" "a", "\xEF\xBB\xBF" "a",
                            "<b>a</b>", "<img>", "&lt;b;", "<btn_A>", "<n>", "{{a}}", "%s", "%n", "a\\n", "\"a\"", "a/b", "\xFF", "\xC3", "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80"})
        CHECK(is(bad, NameProblem::Letter));
    CHECK(checkName(std::string("a\0b", 3)).problem == NameProblem::Letter);
    CHECK(sameName(u"Ana", u"aNA") && sameName(u"\u00c9ric", u"\u00e9RIC") && !sameName(u"Ana", u"Anna") && !sameName(u"Ana", u"An\u00e0"));
    std::mt19937 random(2);
    for (int i = 0; i < 200000; ++i) {
        std::string text;
        for (unsigned n = random() % 14; n > 0; --n) text += static_cast<char>(random() % 256);
        const Name name = checkName(text);
        CHECK(name.text.size() <= kMostLetters && (name.problem == NameProblem::None) == !name.text.empty());
    }
}

static void codes() {
    CHECK(makeQr("a").size == 21 && makeQr(std::string(14, 'a')).size == 21 && makeQr(std::string(15, 'a')).size == 25);
    CHECK(makeQr(std::string(213, 'a')).size == 57 && makeQr(std::string(214, 'a')).size == 0);
    // All the squares of the codes for texts of each length. The number belongs to codes that were the same as those of
    // another program (python-qrcode 8.3.1) and could be read back.
    uint32_t sum = 2166136261u;
    std::string text;
    for (int i = 0; i < 213; ++i) {
        text += static_cast<char>('!' + i * 7 % 90);
        for (const bool dark : makeQr(text).dark) sum = (sum ^ static_cast<uint32_t>(dark)) * 16777619u;
    }
    CHECK(sum == 2967811625u);
}

static void teams() {
    using Here = std::vector<bool>;
    const Here both{true, true}, first{true, false}, second{false, true}, none{false, false};
    Team team;
    team.matchBegins();
    CHECK(team.decider(both) == 0 && team.after(both) == 0);    // before the first turn
    for (int turn = 0; turn < 6; ++turn) {
        team.turnBegins(both);
        CHECK(team.decider(both) == turn % 2 && team.after(both) == (turn + 1) % 2);
    }
    // Somebody stands in for a person who is away, and no longer once they are back.
    CHECK(team.decider(both) == 1 && team.decider(first) == 0 && team.decider(second) == 1 && team.decider(none) == Team::kNobody);
    team.turnBegins(second);
    CHECK(team.decider(second) == 1 && team.decider(both) == 1);
    team.turnBegins(none);
    CHECK(team.decider(none) == Team::kNobody && team.decider(both) == 1);
    // A new way counts from the next turn, or at once before the match.
    team.choose(Deciding::First);
    CHECK(team.how() == Deciding::Turns && team.next() == Deciding::First && team.decider(both) == 1 && team.after(both) == Team::kEverybody);
    team.turnBegins(both);
    CHECK(team.decider(both) == Team::kEverybody && team.decider(none) == Team::kNobody);
    team.choose(Deciding::Captain);
    team.turnBegins(both);
    CHECK(team.decider(both) == 0);
    team.promote(1);
    team.turnBegins(both);
    CHECK(team.decider(both) == 1 && team.decider(first) == 0 && team.after(both) == 1);
    team.matchBegins();
    team.choose(Deciding::Turns);
    CHECK(team.how() == Deciding::Turns && team.decider(both) == 0);
    // Alone, and after somebody left.
    team.turnBegins(both);
    team.turnBegins(both);
    team.left(0);
    CHECK(team.decider({true}) == 0 && team.captain() == 0);
    team.turnBegins({true});
    CHECK(team.decider({true}) == 0);
}

static void votes() {
    const auto is = [](Vote vote, int pick, int amount) { return vote.pick == pick && vote.amount == amount; };
    CHECK(is(mostWanted({{2, 0}}, 7), 2, 0));
    CHECK(is(mostWanted({{2, 0}, {1, 0}, {2, 0}}, 1), 2, 0));
    bool first = false, second = false, third = false;    // 0 and 3 are level, 5 isn't
    for (std::uint32_t chance = 0; chance < 8; ++chance) {
        const int pick = mostWanted({{0, 0}, {3, 0}, {3, 0}, {0, 0}, {5, 0}}, chance).pick;
        first |= pick == 0, second |= pick == 3, third |= pick == 5;
    }
    CHECK(first && second && !third);
    CHECK(is(mostWanted({{0, 99}, {0, 1}, {0, 5}, {1, 50}}, 3), 0, 5));
    CHECK(is(mostWanted({{0, 99}, {0, 10}}, 3), 0, 10));    // the lower one of two
    CHECK(openTeams({}, 4) == 2 && openTeams({1}, 4) == 2 && openTeams({1, 1}, 4) == 2 && openTeams({2, 1}, 4) == 2);
    CHECK(openTeams({2, 2}, 4) == 3 && openTeams({2, 2, 1}, 4) == 3 && openTeams({2, 2, 2}, 4) == 4 && openTeams({60, 60, 60, 60}, 4) == 4);
    CHECK(openTeams({}, 1) == 1 && openTeams({5}, 1) == 1 && openTeams({5, 5}, 2) == 2 && openTeams({2, 2, 2}, 2) == 3);    // those that are there stay
    CHECK(smallestTeam({}, 5) == -1 && smallestTeam({-1, -1}, 5) == -1);
    CHECK(smallestTeam({2, -1, 1, 3}, 9) == 2);
    CHECK(smallestTeam({1, -1, 1}, 0) == 0 && smallestTeam({1, -1, 1}, 1) == 2);
}

int main() {
    teams();
    votes();
    messages();
    names();
    codes();
    std::printf(failures ? "%d checks failed\n" : "all passed\n", failures);
    return failures != 0;
}
