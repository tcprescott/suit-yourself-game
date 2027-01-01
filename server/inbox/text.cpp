#include "text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>

namespace inbox {
namespace {

constexpr const char* kGap = "\u200b";

void put(std::string& out, char32_t c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 0x3F));
    else if (c < 0x10000) ((out += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
    else (((out += static_cast<char>(0xF0 | c >> 18)) += static_cast<char>(0x80 | (c >> 12 & 0x3F))) += static_cast<char>(0x80 | (c >> 6 & 0x3F))) += static_cast<char>(0x80 | (c & 0x3F));
}

std::optional<std::u32string> decode(const std::string& text) {
    std::u32string out;
    for (size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i++]);
        const int more = first < 0x80 ? 0 : first >= 0xC2 && first < 0xE0 ? 1 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xF0 && first < 0xF5 ? 3 : -1;
        if (more < 0 || text.size() - i < static_cast<size_t>(more)) return {};
        char32_t c = more == 0 ? first : first & (0x3F >> more);
        for (int j = 0; j < more; ++j) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xC0) != 0x80) return {};
            c = c << 6 | (next & 0x3F);
        }
        if ((more == 2 && c < 0x800) || (more == 3 && c < 0x10000) || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return {};
        out += c;
    }
    return out;
}

bool isInvisible(char32_t c) {
    static constexpr struct { char32_t first, last; } kRanges[] = {
        {0, 0x1F}, {0x7F, 0x9F}, {0xAD, 0xAD}, {0x600, 0x605}, {0x61C, 0x61C}, {0x6DD, 0x6DD}, {0x70F, 0x70F}, {0x890, 0x891}, {0x8E2, 0x8E2}, {0x115F, 0x1160},
        {0x180E, 0x180E}, {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F}, {0x3164, 0x3164}, {0xE000, 0xF8FF}, {0xFDD0, 0xFDEF}, {0xFEFF, 0xFEFF},
        {0xFFA0, 0xFFA0}, {0xFFF0, 0xFFFB}, {0x110BD, 0x110BD}, {0x110CD, 0x110CD}, {0x13430, 0x1343F}, {0x1BCA0, 0x1BCA3}, {0x1D173, 0x1D17A}, {0xE0000, 0x10FFFF}};
    return (c & 0xFFFE) == 0xFFFE || std::any_of(std::begin(kRanges), std::end(kRanges), [&](const auto& r) { return c >= r.first && c <= r.last; });
}
bool isSpace(char32_t c) { return c == ' ' || c == '\n' || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000; }

struct JsonReader {
    const std::string& in;
    size_t at = 0;

    char next() {
        while (at < in.size() && (in[at] == ' ' || in[at] == '\t' || in[at] == '\n' || in[at] == '\r')) ++at;
        return at < in.size() ? in[at] : '\0';
    }
    bool take(char c) { return next() == c && ++at; }
    bool hex(char32_t& out) {
        if (in.size() - at < 4) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = in[at++];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return false;
            out = out << 4 | static_cast<char32_t>(digit);
        }
        return true;
    }
    bool text(std::string& out) {
        if (!take('"')) return false;
        while (at < in.size()) {
            const char c = in[at++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') { out += c; continue; }
            if (at >= in.size()) return false;
            const char what = in[at++];
            char32_t code = 0, low = 0;
            switch (what) {
                case '"': case '\\': case '/': out += what; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u':
                    if (!hex(code)) return false;
                    if (code >= 0xD800 && code < 0xDC00 && in.compare(at, 2, "\\u") == 0) {
                        const size_t before = at;
                        at += 2;
                        if (!hex(low)) return false;
                        if (low >= 0xDC00 && low < 0xE000) code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        else at = before;
                    }
                    put(out, code >= 0xD800 && code < 0xE000 ? U'\uFFFD' : code);
                    break;
                default: return false;
            }
        }
        return false;
    }
    // Any value. Only texts are kept.
    bool value(int depth, std::string* out) {
        const char c = next();
        std::string ignored;
        if (c == '"') return text(out ? *out : ignored);
        if (c == '{' || c == '[') {
            if (depth > 8) return false;
            const char end = c == '{' ? '}' : ']';
            ++at;
            if (take(end)) return true;
            do {
                std::string name;
                if (c == '{' && (!text(name) || !take(':'))) return false;
                if (!value(depth + 1, nullptr)) return false;
            } while (take(','));
            return take(end);
        }
        const size_t from = at;
        while (at < in.size() && (std::string("+-.").find(in[at]) != std::string::npos || (in[at] >= '0' && in[at] <= '9') || (in[at] >= 'A' && in[at] <= 'Z') || (in[at] >= 'a' && in[at] <= 'z'))) ++at;
        return at > from;
    }
};

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isHex(char c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool isWord(char c) { return isDigit(c) || c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

}  // namespace

std::optional<std::map<std::string, std::string>> readJson(const std::string& json) {
    if (!decode(json)) return {};
    JsonReader r{json};
    std::map<std::string, std::string> all;
    if (!r.take('{')) return {};
    if (!r.take('}')) {
        do {
            std::string name, value;
            if (!r.text(name) || !r.take(':')) return {};
            const bool isText = r.next() == '"';
            if (!r.value(0, &value)) return {};
            if (isText) all[name] = value;
            else all.erase(name);
        } while (r.take(','));
        if (!r.take('}')) return {};
    }
    r.next();
    if (r.at != json.size()) return {};
    return all;
}

std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') (out += '\\') += c;
        else if (static_cast<unsigned char>(c) < 0x20) {
            char code[8];
            std::snprintf(code, sizeof(code), "\\u%04x", c);
            out += code;
        } else out += c;
    }
    return out + '"';
}

std::string visible(const std::string& text, size_t longest, bool lines) {
    const std::u32string all = decode(text).value_or(U"");
    std::u32string clean;
    for (size_t i = 0; i < all.size() && clean.size() < longest; ++i) {
        const char32_t c = all[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < all.size() && all[i + 1] == '\n') ++i;
            clean += lines ? U'\n' : U' ';
        } else if (c == '\t') clean += U' ';
        else if (!isInvisible(c)) clean += c;
    }
    size_t from = 0, to = clean.size();
    while (from < to && isSpace(clean[from])) ++from;
    while (to > from && isSpace(clean[to - 1])) --to;
    std::string out;
    for (; from < to; ++from) put(out, clean[from]);
    return out;
}

std::string harmless(const std::string& text) {
    std::string out;
    const auto digitAt = [&](size_t i) { return i < text.size() && isDigit(text[i]); };
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (!isWord(c)) {
            ++i;
            if (c == '&') out += "&amp;";
            else if (c == '<') out += "&lt;";
            else if (c == '[' || c == ']' || c == '`') (out += '\\') += c;
            else if (c == '@' || (c == '#' && digitAt(i)) || (c == ':' && text.compare(i, 2, "//") == 0)) (out += c) += kGap;
            else out += c;
            continue;
        }
        size_t end = i;
        while (end < text.size() && isWord(text[end])) ++end;
        const std::string word = text.substr(i, end - i);
        i = end;
        std::string small = word;
        for (char& letter : small) if (letter >= 'A' && letter <= 'Z') letter = static_cast<char>(letter + 32);
        if (word.size() >= 7 && word.size() <= 40 && std::all_of(word.begin(), word.end(), isHex)) {  // Like a commit's.
            for (size_t j = 0; j < word.size(); ++j) {
                if (j && j % 6 == 0) out += kGap;
                out += word[j];
            }
        } else out += word;
        if (small == "www" && end < text.size() && text[end] == '.') out += kGap;
        if (small == "gh" && end < text.size() && text[end] == '-' && digitAt(end + 1)) {
            (out += '-') += kGap;
            ++i;
        }
    }
    return out;
}

std::string withoutMentions(const std::string& text) {
    std::string out;
    for (const char c : text) {
        out += c;
        if (c == '@') out += kGap;
    }
    return out;
}

}  // namespace inbox
