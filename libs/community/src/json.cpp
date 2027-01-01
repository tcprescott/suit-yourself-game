#include "json.h"

#include <charconv>
#include <cmath>
#include <cstdint>

namespace community {
namespace {

constexpr int kDeepest = 32;
constexpr std::size_t kMostValues = 500000; // each takes far more memory than text; the list of boards has a few thousand

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    std::optional<Json> all() {
        Json value;
        if (!read(value, 0)) return std::nullopt;
        space();
        if (at_ != s_.size()) return std::nullopt;
        return value;
    }

private:
    void space() {
        while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\t' || s_[at_] == '\n' || s_[at_] == '\r')) ++at_;
    }
    bool take(char c) {
        space();
        if (at_ >= s_.size() || s_[at_] != c) return false;
        ++at_;
        return true;
    }
    bool word(std::string_view w) {
        if (s_.substr(at_, w.size()) != w) return false;
        at_ += w.size();
        return true;
    }

    bool read(Json& out, int depth) {
        space();
        if (at_ >= s_.size() || depth > kDeepest || ++values_ > kMostValues) return false;
        switch (s_[at_]) {
        case 'n': return word("null");
        case 't': out.type = Json::Type::Bool; out.flag = true; return word("true");
        case 'f': out.type = Json::Type::Bool; return word("false");
        case '"': out.type = Json::Type::String; return string(out.string);
        case '[':
            ++at_;
            out.type = Json::Type::List;
            if (take(']')) return true;
            do {
                if (!read(out.list.emplace_back(), depth + 1)) return false;
            } while (take(','));
            return take(']');
        case '{':
            ++at_;
            out.type = Json::Type::Object;
            if (take('}')) return true;
            do {
                std::string name;
                space();
                if (!string(name) || !take(':')) return false;
                Json value;
                if (!read(value, depth + 1)) return false;
                out.object[name] = std::move(value);
            } while (take(','));
            return take('}');
        default: {
            out.type = Json::Type::Number;
            // Read by hand, because not every standard library can turn text into a double without a locale.
            const std::size_t start = at_;
            const bool minus = at_ < s_.size() && s_[at_] == '-';
            if (minus) ++at_;
            double value = 0;
            std::size_t digits = 0;
            for (; at_ < s_.size() && s_[at_] >= '0' && s_[at_] <= '9'; ++at_, ++digits) value = value * 10 + (s_[at_] - '0');
            if (digits == 0) { at_ = start; return false; }
            if (at_ < s_.size() && s_[at_] == '.') {
                double part = 0.1;
                for (++at_; at_ < s_.size() && s_[at_] >= '0' && s_[at_] <= '9'; ++at_, part /= 10) value += (s_[at_] - '0') * part;
            }
            if (at_ < s_.size() && (s_[at_] == 'e' || s_[at_] == 'E')) {
                ++at_;
                if (at_ < s_.size() && s_[at_] == '+') ++at_;
                int power = 0;
                const auto [end, error] = std::from_chars(s_.data() + at_, s_.data() + s_.size(), power);
                if (error != std::errc()) return false;
                at_ = static_cast<std::size_t>(end - s_.data());
                value *= std::pow(10.0, power);
            }
            out.number = minus ? -value : value;
            return std::isfinite(out.number);
        }
        }
    }

    bool hex(std::uint32_t& out) {
        if (s_.size() - at_ < 4) return false;
        const auto [end, error] = std::from_chars(s_.data() + at_, s_.data() + at_ + 4, out, 16);
        if (error != std::errc() || end != s_.data() + at_ + 4) return false;
        at_ += 4;
        return true;
    }

    static void utf8(std::uint32_t c, std::string& out) {
        const auto put = [&](std::uint32_t b) { out += static_cast<char>(b); };
        if (c < 0x80) put(c);
        else if (c < 0x800) { put(0xC0 | c >> 6); put(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { put(0xE0 | c >> 12); put(0x80 | (c >> 6 & 0x3F)); put(0x80 | (c & 0x3F)); }
        else { put(0xF0 | c >> 18); put(0x80 | (c >> 12 & 0x3F)); put(0x80 | (c >> 6 & 0x3F)); put(0x80 | (c & 0x3F)); }
    }

    bool string(std::string& out) {
        if (at_ >= s_.size() || s_[at_] != '"') return false;
        for (++at_; at_ < s_.size(); ++at_) {
            const char c = s_[at_];
            if (c == '"') { ++at_; return true; }
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') { out += c; continue; }
            if (++at_ >= s_.size()) return false;
            switch (s_[at_]) {
            case '"': case '\\': case '/': out += s_[at_]; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                ++at_;
                std::uint32_t code = 0;
                if (!hex(code)) return false;
                if (code >= 0xD800 && code < 0xDC00) {
                    std::uint32_t low = 0;
                    if (!word("\\u") || !hex(low) || low < 0xDC00 || low > 0xDFFF) return false;
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                } else if (code >= 0xDC00 && code < 0xE000) {
                    return false;
                }
                utf8(code, out);
                --at_;
                break;
            }
            default: return false;
            }
        }
        return false;
    }

    std::string_view s_;
    std::size_t at_ = 0, values_ = 0;
};

} // namespace

const Json& Json::operator[](const std::string& name) const {
    static const Json none;
    const auto it = object.find(name);
    return it == object.end() ? none : it->second;
}

std::string Json::text() const {
    if (type == Type::String) return string;
    if (type == Type::Number && number == std::floor(number) && std::fabs(number) < 1e15)
        return std::to_string(static_cast<long long>(number));
    if (type == Type::Number) {
        std::string s = std::to_string(number); // "1.500000"
        s.erase(s.find_last_not_of('0') + 1);
        return s;
    }
    return {};
}

std::optional<Json> readJson(std::string_view text) { return Reader(text).all(); }

} // namespace community
