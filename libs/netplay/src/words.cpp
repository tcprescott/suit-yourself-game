#include "words.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace netplay {
namespace {

// Written with ROT13, so that nobody has to read them here.
const char* const kAnywhere = "shpx avttre avttn snttbg ovgpu juber ergneq cbea uvgyre jvpufre sbgmr raphyre";
const char* const kWhole =
    "phag fuvg ohyyfuvg fuvggl xvxr encr encrq encvfg encvfgf genaal fcvp puvax pbba anmv snt jnax jnaxre "
    "chffl pbpx phz cnxv tbbx jrgonpx qlxr fyhg gjng xlf nffubyr nefpuybpu uherafbua fpuynzcr chgnva pbaaneq "
    "fnybcr raphyr chgr chgn chgb znevpba pnoeba zvreqn cbyyn pnmmb gebvn chggnan";

using Text = std::u32string;

// The text is known to be good UTF-8 by now.
Text decode(const std::string& s) {
    Text out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t first = static_cast<uint8_t>(s[i++]);
        int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
        char32_t c = more == 3 ? first & 7u : more == 2 ? first & 15u : more == 1 ? first & 31u : first;
        for (; more > 0 && i < s.size(); --more) c = c << 6 | (static_cast<uint8_t>(s[i++]) & 63u);
        out.push_back(c);
    }
    return out;
}

bool in(char32_t c, char32_t from, char32_t to) { return c >= from && c <= to; }
bool isInvisible(char32_t c) {
    return c == 0xAD || c == 0x61C || c == 0x180E || in(c, 0x200B, 0x200F) || in(c, 0x202A, 0x202E) || in(c, 0x2060, 0x206F) || c == 0xFEFF ||
           in(c, 0xFFF9, 0xFFFB) || in(c, 0xE0000, 0xE0FFF);
}
bool isAccent(char32_t c) { return in(c, 0x300, 0x36F) || in(c, 0x1AB0, 0x1AFF) || in(c, 0x1DC0, 0x1DFF) || in(c, 0x20D0, 0x20FF) || in(c, 0xFE00, 0xFE0F); }
bool isDigit(char32_t c) { return in(c, '0', '9') || in(c, 0x660, 0x669) || in(c, 0x6F0, 0x6F9) || in(c, 0x966, 0x96F); }
bool isLetter(char32_t c) {
    if (c < 0x80) return in(c | 0x20, 'a', 'z');
    return c >= 0xC0 && c != 0xD7 && c != 0xF7 && !isAccent(c) && !isInvisible(c) && !isDigit(c) && !in(c, 0x2000, 0x2BFF) && !in(c, 0x3000, 0x3004) &&
           !in(c, 0xFE10, 0xFE6F) && c < 0x1F000;
}

// Letters that only look different: wide, round and mathematical ones.
char32_t plainForm(char32_t c) {
    if (in(c, 0xFF01, 0xFF5E)) return c - 0xFEE0;
    if (in(c, 0x24B6, 0x24E9)) return 'a' + (c - 0x24B6) % 26;
    if (in(c, 0x1D400, 0x1D6A3)) return 'a' + (c - 0x1D400) % 26;
    if (in(c, 0x1D7CE, 0x1D7FF)) return '0' + (c - 0x1D7CE) % 10;
    if (c == 0x3002 || c == 0xFF61 || c == 0x2024) return '.';
    return c;
}

// What is left of a letter without its accent. "?" for those that aren't one letter with an accent.
char32_t withoutAccent(char32_t c) {
    static const char kLatin1[] = "aaaaaa?ceeeeiiii?nooooo??uuuuy??";                    // From 0xC0, and again from 0xE0.
    static const char kExtended[] =
        "aaaaaaccccccccdd??eeeeeeeeeegggggggghh??iiiiiiiii???jjkk?llllll????nnnnnn???oooooo??rrrrrrsssssssstttt??uuuuuuuuuuuuwwyyyzzzzzzs";  // From 0x100.
    char plain = '?';
    if (in(c, 0xC0, 0xFF)) plain = kLatin1[(c - 0xC0) % 32];
    if (c == 0xFF) plain = 'y';
    if (in(c, 0x100, 0x17F)) plain = kExtended[c - 0x100];
    static_assert(sizeof(kLatin1) == 33 && sizeof(kExtended) == 129, "one for each character");
    return plain == '?' ? c : static_cast<char32_t>(plain);
}

std::vector<Text> read(const char* words) {
    std::vector<Text> all(1);
    for (; *words; ++words) {
        if (*words == ' ') all.emplace_back();
        else all.back().push_back(static_cast<char32_t>('a' + (*words - 'a' + 13) % 26));
    }
    return all;
}

// Runs of three or more of the same letter become this many.
Text shortened(const Text& word, size_t most) {
    Text out;
    for (size_t i = 0; i < word.size();) {
        size_t end = i;
        while (end < word.size() && word[end] == word[i]) ++end;
        out.append(end - i > 2 ? most : end - i, word[i]);
        i = end;
    }
    return out;
}

}  // namespace

bool isOffensive(const std::string& text) {
    static const std::vector<Text> anywhere = read(kAnywhere), whole = read(kWhole);
    Text letters;
    for (char32_t c : decode(text)) {
        c = withoutAccent(plainForm(c));
        if (isAccent(c) || isInvisible(c)) continue;
        letters.push_back(in(c, 'A', 'Z') ? c + 32 : c);
    }
    for (size_t i = letters.size(); i--;) {
        char32_t& c = letters[i];
        // "!" at the end of a word is only an exclamation mark.
        if (c == '!') c = i + 1 == letters.size() || letters[i + 1] == ' ' ? U' ' : U'i';
        static const Text from = U"013457@$", to = U"oieastas";
        if (const size_t at = from.find(c); at != Text::npos) c = to[at];
    }
    std::vector<Text> words(1);
    for (const char32_t c : letters) {
        if (isLetter(c)) words.back().push_back(c);
        else if (!words.back().empty()) words.emplace_back();
    }
    // Letters written apart: "b a d".
    Text run;
    const size_t count = words.size();
    for (size_t i = 0; i < count; ++i) {
        if (words[i].size() == 1) run += words[i];
        if (words[i].size() != 1 || i + 1 == count) {
            if (run.size() > 1) words.push_back(run);
            run.clear();
        }
    }
    const auto isBad = [&](const Text& w) {
        const auto same = [&](const Text& bad) { return w == bad || (w.size() == bad.size() + 1 && w.back() == 's' && w.compare(0, bad.size(), bad) == 0); };
        return std::any_of(anywhere.begin(), anywhere.end(), [&](const Text& bad) { return w.find(bad) != Text::npos; }) ||
               std::any_of(whole.begin(), whole.end(), same);
    };
    return std::any_of(words.begin(), words.end(), [&](const Text& w) { return isBad(w) || isBad(shortened(w, 1)) || isBad(shortened(w, 2)); });
}

bool hasContact(const std::string& text, bool numbers) {
    Text t;
    for (char32_t c : decode(text)) {
        c = plainForm(c);
        if (!isInvisible(c)) t.push_back(in(c, 'A', 'Z') ? c + 32 : c);
    }
    const auto at = [&](size_t i) { return i < t.size() ? t[i] : U'\0'; };
    const auto isWord = [&](size_t i) { return isLetter(at(i)) || isDigit(at(i)); };
    static const std::vector<Text> endings = {U"com", U"net", U"org", U"gg", U"io", U"tv", U"co", U"uk", U"fr", U"eu", U"app", U"dev", U"link", U"xyz", U"info", U"ly", U"ru", U"live"};
    if (t.find(U"http:") != Text::npos || t.find(U"https:") != Text::npos || t.find(U"www.") != Text::npos) return true;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == '@' && (isLetter(at(i + 1)) || at(i + 1) == '_')) return true;
        if (t[i] != '.' || i == 0 || !isWord(i - 1)) continue;
        size_t end = i + 1;
        while (isLetter(at(end))) ++end;
        if (end - i > 2 && at(end) == '/' && isWord(end + 1)) return true;
        if (!isWord(end) && std::count(endings.begin(), endings.end(), t.substr(i + 1, end - i - 1))) return true;
    }
    if (!numbers) return false;

    // Runs of digits are words too: dates and round sums of gold are fine.
    struct Part { bool digits; Text text; };
    std::vector<Part> parts;
    for (const char32_t c : t) {
        if (parts.empty() || parts.back().digits != isDigit(c)) parts.push_back({isDigit(c), {}});
        parts.back().text.push_back(c);
    }
    const auto size = [&](size_t i) { return i < parts.size() && parts[i].digits ? parts[i].text.size() : 0; };
    const auto isDash = [&](size_t i) { return i < parts.size() && parts[i].text.size() == 1 && Text(U"-./").find(parts[i].text[0]) != Text::npos; };
    const auto isShort = [&](size_t i) { return size(i) == 1 || size(i) == 2; };
    size_t inARow = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const Text& p = parts[i].text;
        if (!parts[i].digits) {
            if (p.find_first_not_of(U" \t()+./-") != Text::npos) inARow = 0;
            continue;
        }
        if (isDash(i + 1) && isShort(i + 2) && isDash(i + 3) && ((size(i) == 4 && isShort(i + 4)) || (isShort(i) && size(i + 4) == 4))) {
            i += 4;
            inARow = 0;
            continue;
        }
        const size_t zeros = p.size() - 1 - std::min(p.find_last_not_of(U'0'), p.size() - 1);
        if (in(p[0], '1', '9') && zeros >= 6 && zeros == p.size() - 1) {
            inARow = 0;
            continue;
        }
        inARow += p.size();
        if (inARow >= 7) return true;
    }
    return false;
}

bool hasOddCharacters(const std::string& text) {
    const Text t = decode(text);
    return std::any_of(t.begin(), t.end(), [](char32_t c) { return c < 0x20 || in(c, 0x7F, 0x9F) || isInvisible(c) || in(c, 0x2028, 0x2029) || in(c, 0xE000, 0xF8FF) || c >= 0xF0000; });
}

}  // namespace netplay
