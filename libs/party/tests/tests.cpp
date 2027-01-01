// The reader for what phones send, and the check of names.
#include <cstdio>
#include <random>
#include <string>

#include "party/message.h"
#include "party/name.h"
#include "party/qr.h"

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

int main() {
    messages();
    names();
    codes();
    std::printf(failures ? "%d checks failed\n" : "all passed\n", failures);
    return failures != 0;
}
