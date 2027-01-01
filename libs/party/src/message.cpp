#include "party/message.h"

#include <cstdint>

namespace party {
namespace {

constexpr size_t kMostEntries = 16;

// The length of the character that starts here, or 0 when it isn't one.
size_t characterAt(std::string_view s, size_t i) {
    const auto at = [&](size_t n) { return n < s.size() ? static_cast<unsigned char>(s[n]) : 0u; };
    const unsigned first = at(i);
    if (first < 0x80) return 1;
    const size_t length = first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    if (length == 0 || i + length > s.size()) return 0;
    for (size_t n = 1; n < length; ++n)
        if ((at(i + n) & 0xC0) != 0x80) return 0;
    const unsigned second = at(i + 1);
    if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second > 0x9F) || (first == 0xF0 && second < 0x90) || (first == 0xF4 && second > 0x8F)) return 0;
    return length;
}

void append(std::string& out, uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | c >> 18);
        out += static_cast<char>(0x80 | (c >> 12 & 0x3F));
        out += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    void space() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\n' || text_[at_] == '\r')) ++at_;
    }
    bool take(char c) {
        space();
        if (at_ >= text_.size() || text_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool atEnd() {
        space();
        return at_ == text_.size();
    }
    std::optional<int> number() {
        space();
        const bool negative = at_ < text_.size() && text_[at_] == '-';
        if (negative) ++at_;
        const size_t start = at_;
        int value = 0;
        while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
            if (at_ - start == 9) return {};
            value = value * 10 + (text_[at_++] - '0');
        }
        if (at_ == start || (at_ - start > 1 && text_[start] == '0')) return {};
        return negative ? -value : value;
    }
    std::optional<std::string> string() {
        if (!take('"')) return {};
        std::string out;
        while (at_ < text_.size()) {
            const char c = text_[at_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) return {};
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size()) return {};
            switch (text_[at_++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                auto unit = hex();
                if (!unit || (*unit >= 0xDC00 && *unit < 0xE000)) return {};
                if (*unit >= 0xD800 && *unit < 0xDC00) {
                    if (text_.substr(at_, 2) != "\\u") return {};
                    at_ += 2;
                    const auto low = hex();
                    if (!low || *low < 0xDC00 || *low >= 0xE000) return {};
                    unit = 0x10000 + ((*unit - 0xD800) << 10) + (*low - 0xDC00);
                }
                append(out, *unit);
                break;
            }
            default: return {};
            }
        }
        return {};
    }
    bool nextIsText() {
        space();
        return at_ < text_.size() && text_[at_] == '"';
    }

private:
    std::optional<uint32_t> hex() {
        if (at_ + 4 > text_.size()) return {};
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return {};
            value = value << 4 | static_cast<uint32_t>(digit);
        }
        return value;
    }

    std::string_view text_;
    size_t at_ = 0;
};

} // namespace

std::string Message::text(const std::string& name) const {
    const auto found = texts.find(name);
    return found == texts.end() ? std::string() : found->second;
}

int Message::number(const std::string& name, int otherwise) const {
    const auto found = numbers.find(name);
    return found == numbers.end() ? otherwise : found->second;
}

bool isUtf8(std::string_view text) {
    for (size_t i = 0; i < text.size();) {
        const size_t length = characterAt(text, i);
        if (length == 0) return false;
        i += length;
    }
    return true;
}

std::optional<Message> readMessage(std::string_view text) {
    if (!isUtf8(text)) return {};
    Reader in(text);
    Message out;
    if (!in.take('{')) return {};
    if (!in.take('}')) {
        do {
            const auto name = in.string();
            if (!name || !in.take(':') || out.texts.size() + out.numbers.size() == kMostEntries) return {};
            if (out.texts.count(*name) != 0 || out.numbers.count(*name) != 0) return {};
            if (in.nextIsText()) {
                auto value = in.string();
                if (!value) return {};
                out.texts.emplace(*name, std::move(*value));
            } else {
                const auto value = in.number();
                if (!value) return {};
                out.numbers.emplace(*name, *value);
            }
        } while (in.take(','));
        if (!in.take('}')) return {};
    }
    if (!in.atEnd()) return {};
    return out;
}

std::string quote(std::string_view text) {
    std::string out = "\"";
    for (size_t i = 0; i < text.size();) {
        const size_t length = characterAt(text, i);
        const char c = text[i];
        if (length == 0) {
            ++i;
            continue;
        }
        if (c == '"' || c == '\\') (out += '\\') += c;
        else if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) out += text.substr(i, length);
        i += length;
    }
    return out + '"';
}

} // namespace party
