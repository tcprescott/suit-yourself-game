#include "party/name.h"

#include <cstdint>
#include <string_view>

namespace party {
namespace {

bool letterOrDigit(uint32_t c) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == 0x152 || c == 0x153) return true;
    // The game's main font has no Ã Å Ð × Ø Ý Þ and no ã å ð ÷ ø ý þ ÿ.
    if (c < 0xC0 || c > 0xFC) return false;
    switch (c < 0xE0 ? c + 0x20 : c) {
        case 0xE3: case 0xE5: case 0xF0: case 0xF7: case 0xF8: case 0xFD: case 0xFE: return false;
        default: return c != 0xDE;
    }
}

bool sign(uint32_t c) { return c < 0x80 && c != 0 && std::string_view(".,-'!?&+#").find(static_cast<char>(c)) != std::string_view::npos; }

// The next character, or 0xFFFFFFFF if the text isn't right.
uint32_t next(const std::string& text, std::size_t& at) {
    const auto byte = [&](std::size_t i) { return i < text.size() ? static_cast<uint8_t>(text[i]) : 0u; };
    const uint32_t first = byte(at++);
    if (first < 0x80) return first;
    const int more = first >= 0xC2 && first < 0xE0 ? 1 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xF0 && first < 0xF5 ? 3 : 0;
    if (more == 0) return 0xFFFFFFFFu;
    uint32_t c = first & (0x3Fu >> more);
    for (int i = 0; i < more; ++i) {
        const uint32_t b = byte(at);
        if ((b & 0xC0) != 0x80) return 0xFFFFFFFFu;
        c = c << 6 | (b & 0x3F);
        ++at;
    }
    return c;
}

char16_t small(char16_t c) {
    if (c >= 'A' && c <= 'Z') return static_cast<char16_t>(c + 0x20);
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return static_cast<char16_t>(c + 0x20);
    return c == 0x152 ? char16_t{0x153} : c;
}

} // namespace

Name checkName(const std::string& utf8) {
    Name name;
    bool any = false, space = false;
    for (std::size_t at = 0; at < utf8.size();) {
        uint32_t c = next(utf8, at);
        if (c == 0x2019) c = '\'';    // phones type a curly one
        if (c == ' ') {
            space = !name.text.empty();
            continue;
        }
        const bool letter = letterOrDigit(c);
        if (!letter && !sign(c)) return {NameProblem::Letter, {}};
        any |= letter;
        if (space) name.text += u' ';
        space = false;
        name.text += static_cast<char16_t>(c);
        if (name.text.size() > kMostLetters) return {NameProblem::Long, {}};
    }
    if (!any) return {NameProblem::Empty, {}};
    return name;
}

bool sameName(const std::u16string& a, const std::u16string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (small(a[i]) != small(b[i])) return false;
    return true;
}

} // namespace party
