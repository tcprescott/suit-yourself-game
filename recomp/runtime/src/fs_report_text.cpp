// See fs_report_text.h.
#include "fs_report_text.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <system_error>

namespace ReportText {
// Named, because the runtime's files are compiled together and share the unnamed namespace.
namespace report_detail {

bool Digit(char c) { return c >= '0' && c <= '9'; }
bool Letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool Plain(char c) { return Digit(c) || Letter(c); }
bool HexDigit(char c) { return Digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool Slash(char c) { return c == '/' || c == '\\'; }
char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
// A letter of any language, or a digit.
bool InWord(char c) { return Plain(c) || static_cast<unsigned char>(c) >= 0x80; }

bool StartsWith(std::string_view text, std::string_view start) {
    if (text.size() < start.size()) return false;
    return std::equal(start.begin(), start.end(), text.begin(), [](char a, char b) { return Lower(a) == Lower(b); });
}

// How much of `text` the folder at its start takes, or 0. One slash matches any, also the two of a text in quotes.
std::size_t FolderAt(std::string_view text, std::string_view folder) {
    std::size_t at = 0;
    for (const char c : folder) {
        if (at >= text.size()) return 0;
        if (Slash(c)) {
            if (!Slash(text[at])) return 0;
            ++at;
            if (at < text.size() && text[at - 1] == '\\' && text[at] == '\\') ++at;
        } else {
            if (Lower(text[at]) != Lower(c)) return 0;
            ++at;
        }
    }
    return at < text.size() && (InWord(text[at]) || text[at] == '_' || text[at] == '-') ? 0 : at;
}

// "C:\Users\Somebody\": the name after a folder that holds the folders of people, as {where it starts, its size}.
std::pair<std::size_t, std::size_t> UserAt(std::string_view text) {
    if (text.empty() || !Slash(text[0])) return {};
    for (const std::string_view home : {"/Users/", "/home/", "/run/media/", "/media/"}) {
        std::size_t at = 0;
        bool same = true;
        for (const char c : home) {
            if (at >= text.size() || (c == '/' ? !Slash(text[at]) : Lower(text[at]) != Lower(c))) {
                same = false;
                break;
            }
            ++at;
            if (c == '/' && at < text.size() && text[at - 1] == '\\' && text[at] == '\\') ++at;
        }
        if (!same) continue;
        std::size_t end = at, firstSpace = std::string_view::npos;
        while (end < text.size() && !Slash(text[end]) && std::string_view("\r\n\"':;<>|").find(text[end]) == std::string_view::npos) {
            if (text[end] == ' ' && firstSpace == std::string_view::npos) firstSpace = end;
            ++end;
        }
        // Names of users can have spaces. Without another slash, the first space ends it.
        if ((end == text.size() || !Slash(text[end])) && firstSpace != std::string_view::npos) end = firstSpace;
        if (end > at) return {at, end - at};
        return {};
    }
    return {};
}

// "~/Smith family/games/board.txt": the folders below the home folder, as {where they start, their size}. Their names can
// have spaces, so rather too much is hidden than too little.
std::pair<std::size_t, std::size_t> BelowHomeAt(std::string_view text) {
    std::size_t start = 0;
    for (const std::string_view home : {"~", "%USERPROFILE%"})
        if (StartsWith(text, home)) start = home.size();
    if (start == 0 || start >= text.size() || !Slash(text[start])) return {};
    while (start < text.size() && Slash(text[start])) ++start;
    std::size_t last = start;
    for (std::size_t at = start; at < text.size() && std::string_view("\r\n\"<>|:;").find(text[at]) == std::string_view::npos; ++at) {
        if (text[at] == ' ' && at + 1 < text.size() && (text[at + 1] == '~' || text[at + 1] == '%' || Slash(text[at + 1]))) break;
        if (Slash(text[at]) && !Slash(text[at - 1])) last = at;
    }
    return {start, last - start};
}

std::size_t EmailAt(std::string_view text) {
    const auto local = [](char c) { return Plain(c) || c == '.' || c == '_' || c == '-' || c == '+'; };
    std::size_t at = 0;
    while (at < text.size() && at < 64 && local(text[at])) ++at;
    if (at == 0 || at >= text.size() || text[at] != '@') return 0;
    const std::size_t domain = ++at;
    while (at < text.size() && (Plain(text[at]) || text[at] == '.' || text[at] == '-')) ++at;
    while (at > domain && !Plain(text[at - 1])) --at;
    const std::size_t dot = text.substr(domain, at - domain).rfind('.');
    if (dot == std::string_view::npos || dot == 0) return 0;
    const std::string_view last = text.substr(domain + dot + 1, at - domain - dot - 1);
    return last.size() >= 2 && std::all_of(last.begin(), last.end(), Letter) ? at : 0;
}

// Four numbers up to 255 with dots. Most versions of drivers have a larger one among them.
std::size_t Ip4At(std::string_view text) {
    std::size_t at = 0;
    std::array<int, 4> numbers{};
    for (std::size_t i = 0; i < 4; ++i) {
        if (i != 0) {
            if (at >= text.size() || text[at] != '.') return 0;
            ++at;
        }
        std::size_t digits = 0;
        for (; at < text.size() && Digit(text[at]) && digits < 4; ++at, ++digits) numbers[i] = numbers[i] * 10 + (text[at] - '0');
        if (digits == 0 || digits > 3 || numbers[i] > 255) return 0;
    }
    if (at < text.size() && (Plain(text[at]) || (text[at] == '.' && at + 1 < text.size() && Digit(text[at + 1])))) return 0;
    // This computer itself, and no address at all.
    return numbers[0] == 127 || numbers[0] == 0 ? 0 : at;
}

// IPv6 and the numbers of network and Bluetooth devices.
std::size_t ColonsAt(std::string_view text) {
    std::size_t end = 0, colons = 0, dashes = 0;
    bool digit = false, twice = false, pairs = true;
    std::size_t group = 0;
    for (; end < text.size() && (HexDigit(text[end]) || text[end] == ':' || text[end] == '-'); ++end) {
        const char c = text[end];
        if (c == ':' || c == '-') {
            (c == ':' ? colons : dashes) += 1;
            if (c == ':' && end + 1 < text.size() && text[end + 1] == ':') twice = true;
            pairs = pairs && group == 2;
            group = 0;
        } else {
            digit = digit || Digit(c);
            ++group;
        }
    }
    if (end < text.size() && (InWord(text[end]) || text[end] == '_')) return 0;
    if (pairs && group == 2 && ((colons == 5 && dashes == 0) || (dashes == 5 && colons == 0))) return end;
    if (dashes != 0 || !digit || end < 6) return 0;
    return colons == 7 || (twice && colons >= 2 && colons <= 7) ? end : 0;
}

// "password=...", "token: ...": where the value starts, or 0.
std::size_t SecretAt(std::string_view text) {
    for (const std::string_view name : {"password", "passwd", "secret", "token", "apikey", "api_key", "authorization", "resume", "key"}) {
        if (!StartsWith(text, name)) continue;
        std::size_t at = name.size();
        if (at < text.size() && text[at] == '"') ++at;
        const std::size_t before = at;
        while (at < text.size() && text[at] == ' ') ++at;
        if (at >= text.size() || (text[at] != '=' && text[at] != ':')) continue;
        if (name == "key" && (text[at] == ':' || at != before)) continue;    // the log speaks of keys of the keyboard
        ++at;
        while (at < text.size() && (text[at] == ' ' || text[at] == '"')) ++at;
        if (StartsWith(text.substr(at), "bearer ")) at += 7;
        return at;
    }
    return 0;
}

std::string Patterns(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const std::string_view rest = text.substr(at);
        const char before = at == 0 ? ' ' : text[at - 1];
        if (Slash(rest[0])) {
            if (const auto [start, size] = UserAt(rest); size != 0) {
                out.append(rest.substr(0, start)).append("<user>");
                at += start + size;
                continue;
            }
        } else if ((rest[0] == '~' || rest[0] == '%') && !InWord(before)) {
            if (const auto [start, size] = BelowHomeAt(rest); size != 0) {
                out.append(rest.substr(0, start)).append("<folders>");
                at += start + size;
                continue;
            }
        } else if (!InWord(before) && before != '_' && before != '.') {
            std::size_t size = 0;
            if (Digit(rest[0]) && (size = Ip4At(rest)) != 0) {
                out += "<network address>";
            } else if ((HexDigit(rest[0]) || rest[0] == ':') && before != ':' && (size = ColonsAt(rest)) != 0) {
                out += "<network address>";
            } else if (Plain(rest[0]) && (size = EmailAt(rest)) != 0) {
                out += "<e-mail>";
            } else if (const std::size_t value = Letter(rest[0]) ? SecretAt(rest) : 0; value != 0) {
                size = value;
                while (size < rest.size() && std::string_view(" \t\r\n\"',;&)").find(rest[size]) == std::string_view::npos) ++size;
                out.append(rest.substr(0, value));
                if (size > value) out += "<hidden>";
            }
            if (size != 0) {
                at += size;
                continue;
            }
        }
        out += rest[0];
        ++at;
    }
    return out;
}

template <class F> void EachLine(std::string_view text, F&& f) {
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        f(line);
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
}

// The text of a JSON string that starts at the quotation mark; `end` gets the place after its last one.
std::string JsonText(std::string_view text, std::size_t at, std::size_t& end) {
    std::string out;
    for (++at; at < text.size() && text[at] != '"'; ++at) {
        if (text[at] == '\\' && at + 1 < text.size()) ++at;
        out += text[at];
    }
    end = std::min(at + 1, text.size());
    return out;
}

std::string HexOf(std::string_view bytes) {
    std::string out;
    for (const char c : bytes) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", static_cast<unsigned char>(c));
        out += two;
    }
    return out;
}

// The game's own text: UTF-16, the high byte first.
std::string Wide(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        const std::size_t size = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        uint32_t code = size == 1 ? c : c & (0xFFu >> (size + 1));
        for (std::size_t k = 1; k < size && i + k < text.size(); ++k) code = code << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
        i += size;
        if (code >= 0x10000) continue;    // the game has no such letters
        out += static_cast<char>(code >> 8);
        out += static_cast<char>(code & 0xFF);
    }
    return out;
}

// Puts an x in the place of each letter of `name` in a text of hexadecimal numbers, so nothing else moves.
void HideInHex(std::string& hex, const std::string& name) {
    const auto replace = [&hex](const std::string& what, const std::string& with) {
        if (what.empty()) return;
        for (std::size_t at = 0; (at = hex.find(what, at)) != std::string::npos;) {
            if (at % 2 != 0) {
                ++at;
                continue;
            }
            for (std::size_t i = 0; i < what.size(); ++i) hex[at + i] = with[i % with.size()];
            at += what.size();
        }
    };
    replace(HexOf(Wide(name)), "0078");
    replace(HexOf(name), "78");
}

// Where the value of a key starts in a line of JSON, or npos.
std::size_t ValueOf(std::string_view line, std::string_view key) {
    const std::string wanted = "\"" + std::string(key) + "\":";
    const std::size_t at = line.find(wanted);
    return at == std::string_view::npos ? at : at + wanted.size();
}

} // namespace report_detail
using namespace report_detail;

void Cleaner::add(Rule rule) {
    // The last one counts: in a match, somebody is "Player 1" and no longer "<name 3>".
    std::erase_if(rules_, [&rule](const Rule& other) {
        return other.path == rule.path && std::equal(other.text.begin(), other.text.end(), rule.text.begin(), rule.text.end(), [](char a, char b) { return Lower(a) == Lower(b); });
    });
    rules_.push_back(std::move(rule));
    std::stable_sort(rules_.begin(), rules_.end(), [](const Rule& a, const Rule& b) { return a.text.size() > b.text.size(); });
    for (auto& list : first_) list.clear();
    for (std::size_t i = 0; i < rules_.size(); ++i) first_[static_cast<unsigned char>(Lower(rules_[i].text[0]))].push_back(i);
}

void Cleaner::word(const std::string& text, const std::string& instead) {
    std::size_t from = 0, to = text.size();
    while (from < to && static_cast<unsigned char>(text[from]) <= ' ') ++from;
    while (to > from && static_cast<unsigned char>(text[to - 1]) <= ' ') --to;
    if (from < to) add({text.substr(from, to - from), instead, false});
}

void Cleaner::folder(const std::string& path, const std::string& instead) {
    std::string plain = path;
    while (!plain.empty() && Slash(plain.back())) plain.pop_back();
    for (char& c : plain)
        if (c == '\\') c = '/';
    // Not a whole disk, nor "." or the like.
    if (plain.find('/') == std::string::npos) return;
    add({plain, instead, true});
}

std::string Cleaner::words(std::string_view text, bool json) const {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        std::size_t taken = 0;
        const char before = at == 0 ? ' ' : text[at - 1];
        const std::string_view rest = text.substr(at);
        const char first = rest[0] == '\\' ? '/' : Lower(rest[0]);
        for (const std::size_t i : first_[static_cast<unsigned char>(first)]) {
            const Rule& rule = rules_[i];
            if (rule.path) {
                taken = FolderAt(rest, rule.text);
            } else if (StartsWith(rest, rule.text)) {
                const char after = rest.size() > rule.text.size() ? rest[rule.text.size()] : ' ';
                const bool alone = !(InWord(rule.text.front()) && InWord(before)) && !(InWord(rule.text.back()) && InWord(after));
                const bool keyOrValue = json && ((before == '"' && after == '"') || before == '_' || after == '_');
                if (alone && !keyOrValue) taken = rule.text.size();
            }
            if (taken != 0) {
                out += rule.instead;
                break;
            }
        }
        if (taken == 0) {
            out += rest[0];
            taken = 1;
        }
        at += taken;
    }
    return out;
}

std::string Cleaner::clean(std::string_view text) const { return Patterns(words(text, false)); }

// The patterns are for free text, and the logs of matches have none but names.
std::string Cleaner::cleanJson(std::string_view line) const { return words(line, true); }

bool IsGameName(std::string_view name) {
    static constexpr std::array<std::string_view, 32> kNames{
        "Mario", "Luigi", "Peach", "Daisy", "Yoshi", "Birdo", "Toad", "Wario", "Waluigi", "Donkey Kong", "Diddy Kong", "Bowser",
        "Bowser Jr.", "Slime", "Princessa", "Princa", "Angelo", "Yangus", "Jessica", "Platypunk", "Kiryl", "Alena", "Carver", "Bianca",
        "Stella", "Patty", "Dragonlord", "Lakitu", "Goodybag", "Healslime", "Guest", "Player"};
    if (std::find(kNames.begin(), kNames.end(), name) != kNames.end()) return true;
    return name.size() == 8 && name.substr(0, 7) == "Player " && Digit(name[7]);
}

std::string Console(std::string_view log, const Cleaner& cleaner) {
    constexpr std::string_view kStart = "[runtime] ";
    std::string out;
    std::size_t traced = 0;
    EachLine(log, [&](std::string_view line) {
        const std::string_view said = StartsWith(line, kStart) ? line.substr(kStart.size()) : std::string_view{};
        // With FS_TEST_... on, the raw messages of an online match, which can have names in them as numbers.
        for (const std::string_view raw : {"Online: from ", "Online: took ", "Online: decided ", "Online: settings ", "Online: arcade result "}) {
            if (!StartsWith(said, raw)) continue;
            ++traced;
            return;
        }
        if (StartsWith(said, "args=") && said.size() > 5) {
            out.append(kStart).append("args=<hidden>\n");
            return;
        }
        for (const std::string_view room : {"Party mode: room ", "Party mode: back in room "}) {
            if (!StartsWith(said, room)) continue;
            out.append(kStart).append(room).append("<room code>\n");
            return;
        }
        out.append(cleaner.clean(line)).append("\n");
    });
    if (traced != 0) out += "(" + std::to_string(traced) + " lines with raw messages of an online match are left out)\n";
    return out;
}

std::string Settings(std::string_view toml) {
    const auto trim = [](std::string_view text) {
        while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
        return text;
    };
    const auto isName = [](std::string_view text) {
        return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return Plain(c) || c == '_' || c == '-' || c == '.'; });
    };
    // Texts in these can only be one of our own words, or the name of a key or button.
    static constexpr std::array<std::string_view, 4> kOpenKeys{"graphics_api", "display_mode", "wii_sensor_bar", "pack"};
    static constexpr std::array<std::string_view, 4> kOpenSections{"chat", "controller", "controller_buttons", "keys"};
    std::string out, section, pendingHeader;
    char open = 0;    // inside a value of several lines
    EachLine(toml, [&](std::string_view whole) {
        const std::string_view line = trim(whole);
        if (open != 0) {
            const bool ends = open == ']' ? line.find(']') != std::string_view::npos : line.find(std::string(3, open)) != std::string_view::npos;
            if (ends) open = 0;
            return;
        }
        if (line.empty() || line[0] == '#') return;
        if (line[0] == '[') {
            const std::string_view name = trim(line.substr(1, line.find(']') == std::string_view::npos ? 0 : line.find(']') - 1));
            section = isName(name) ? std::string(name) : "other";
            pendingHeader = "[" + section + "]\n";
            return;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) return;
        const std::string_view key = trim(line.substr(0, equals)), value = trim(line.substr(equals + 1));
        if (!isName(key) || value.empty()) return;
        std::string shown;
        const bool number = std::all_of(value.begin(), value.end(), [](char c) { return Digit(c) || c == '.' || c == '-' || c == '+' || c == 'e'; });
        const bool ours = std::find(kOpenKeys.begin(), kOpenKeys.end(), key) != kOpenKeys.end() ||
                          std::find(kOpenSections.begin(), kOpenSections.end(), section) != kOpenSections.end();
        if (value == "true" || value == "false" || number) {
            shown = value;
        } else if (value.substr(0, 3) == "\"\"\"" || value.substr(0, 3) == "'''") {
            if (value.size() < 6 || value.substr(value.size() - 3) != value.substr(0, 3)) open = value[0];
            shown = "(a text, left out)";
        } else if (value[0] == '[') {
            if (value.find(']') == std::string_view::npos) open = ']';
            shown = ours && open == 0 ? std::string(value) : "(a list, left out)";
        } else {
            shown = ours ? std::string(value) : "(a text, left out)";
        }
        out += pendingHeader;
        pendingHeader.clear();
        out.append(key).append(" = ").append(shown).append("\n");
    });
    return out;
}

Match CleanMatch(std::string_view text, std::string_view lines, Cleaner cleaner) {
    const std::string_view start = lines.substr(0, lines.find('\n'));
    std::size_t at = ValueOf(start, "players");
    if (at == std::string_view::npos || at >= start.size() || start[at] != '[') return {};
    std::vector<std::pair<std::string, std::string>> people;
    std::string names = "[";
    ++at;
    for (int player = 1; at < start.size() && start[at] == '"'; ++player) {
        std::string name = JsonText(start, at, at);
        if (at < start.size() && start[at] == ',') ++at;
        if (!name.empty() && !IsGameName(name)) {
            people.emplace_back(name, "Player " + std::to_string(player));
            name = people.back().second;
        }
        names += (names.size() > 1 ? ",\"" : "\"") + name + "\"";
    }
    const std::size_t afterNames = at;
    if (at >= start.size() || start[at] != ']') return {};    // cut off, so not every name is known
    for (const auto& [name, instead] : people) cleaner.word(name, instead);

    // The names are also in the settings, which are written as numbers.
    const std::size_t beforeNames = ValueOf(start, "players");
    std::string head(start.substr(0, beforeNames));
    for (const std::string_view key : {"settings", "match_setup"}) {
        const std::size_t value = ValueOf(head, key);
        if (value == std::string_view::npos || head[value] != '"') continue;
        const std::size_t end = head.find('"', value + 1);
        if (end == std::string::npos) continue;
        std::string hex = head.substr(value + 1, end - value - 1);
        for (const auto& person : people) HideInHex(hex, person.first);
        head.replace(value + 1, end - value - 1, hex);
    }
    // Numbers in hexadecimal are no words, so the cleaner leaves them alone.
    Match out;
    out.lines = cleaner.cleanJson(head) + names + cleaner.cleanJson(start.substr(afterNames));
    out.lines += '\n';
    if (start.size() + 1 < lines.size()) out.lines += cleaner.cleanJson(lines.substr(start.size() + 1));
    out.text = cleaner.clean(text);
    return out;
}

std::string Computer(std::string_view log) {
    struct Wanted {
        std::string_view inLine, label;
    };
    static constexpr std::array<Wanted, 9> kWanted{{{"system_info] OS: ", "System"}, {"system_info] CPU model: ", "Processor"},
        {"system_info] Architecture: ", "Architecture"}, {"system_info] Memory: ", "Memory"}, {"  Device: ", "Graphics card"},
        {"  Driver: ", "Graphics driver"}, {"graphics backend: ", "Drawn with"}, {"[runtime] graphics_api=", "Graphics setting"},
        {"window=", "Window"}}};
    std::array<std::string, kWanted.size()> found;
    EachLine(log, [&](std::string_view line) {
        for (std::size_t i = 0; i < kWanted.size(); ++i) {
            const std::size_t at = line.find(kWanted[i].inLine);
            if (at == std::string_view::npos) continue;
            std::string_view value = line.substr(at + kWanted[i].inLine.size());
            if (kWanted[i].label == "Window") {
                if (line.find("video.widescreen=") == std::string_view::npos) continue;
                value = value.substr(0, value.find(' '));
            }
            found[i] = value;
        }
    });
    std::string out;
    for (std::size_t i = 0; i < kWanted.size(); ++i)
        if (!found[i].empty()) out.append(kWanted[i].label).append(": ").append(found[i]).append("\n");
    return out;
}

std::string MatchLogName(std::string_view log) {
    constexpr std::string_view kLine = "[runtime] Match log: ";
    std::string name;
    EachLine(log, [&](std::string_view line) {
        if (!StartsWith(line, kLine)) return;
        line = line.substr(line.find_last_of("/\\") == std::string_view::npos ? kLine.size() : line.find_last_of("/\\") + 1);
        if (line.size() > 4 && line.substr(line.size() - 4) == ".txt") name = line.substr(0, line.size() - 4);
    });
    return name;
}

bool GotGoing(std::string_view log) { return log.find("[gx] GX worker started") != std::string_view::npos; }

std::string Shorten(std::string_view text, std::size_t beginning, std::size_t end) {
    if (text.size() <= beginning + end) return std::string(text);
    std::size_t first = text.rfind('\n', beginning), last = text.find('\n', text.size() - end);
    first = first == std::string_view::npos ? 0 : first + 1;
    last = last == std::string_view::npos ? text.size() : last + 1;
    const auto lines = std::count(text.begin() + static_cast<std::ptrdiff_t>(first), text.begin() + static_cast<std::ptrdiff_t>(last), '\n');
    return std::string(text.substr(0, first)) + "(" + std::to_string(lines) + " lines are left out here)\n" + std::string(text.substr(last));
}

std::vector<Run> Runs(const std::filesystem::path& logs, unsigned long self) {
    std::vector<Run> runs;
    std::error_code error;
    for (std::filesystem::directory_iterator it(logs, error), end; !error && it != end; it.increment(error)) {
        // base_SECONDS_pidNUMBER
        const std::string name = it->path().filename().string();
        const std::size_t pid = name.rfind("_pid"), under = pid == std::string::npos || pid == 0 ? pid : name.rfind('_', pid - 1);
        if (pid == std::string::npos || under == std::string::npos) continue;
        Run run;
        const char* const stop = name.data() + pid;
        if (const auto [end2, wrong] = std::from_chars(name.data() + under + 1, stop, run.started); wrong != std::errc{} || end2 != stop) continue;
        run.own = name.substr(pid + 4) == std::to_string(self);
        run.folder = it->path();
        std::error_code ignored;
        for (std::filesystem::directory_iterator file(run.folder, ignored), last; !ignored && file != last; file.increment(ignored)) {
            const std::string inside = file->path().filename().string();
            if (inside == "crash_freeze.txt") run.frozen = true;    // see fs_freeze.h
            else if (inside.rfind("crash_", 0) == 0) run.crashed = true;
            if (inside == "report-offered") run.offered = true;
        }
        // A crash after the freeze tells more.
        if (run.crashed) run.frozen = false;
        run.crashed = run.crashed || run.frozen;
        runs.push_back(std::move(run));
    }
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.started > b.started; });
    // Systems use the numbers of programs again, so only the newest with ours is this run.
    if (const auto own = std::find_if(runs.begin(), runs.end(), [](const Run& run) { return run.own; }); own != runs.end()) runs.erase(own);
    return runs;
}

std::string Compose(const std::string& build, const std::string& made, const std::string& description, const std::vector<Section>& sections) {
    std::string out = "Suit Yourself: a report of a problem\nMade " + made + " by build " + build +
                      "\n\nNames of people, room codes, folders and network addresses are taken out. No program\n"
                      "finds everything, so read it before you send it.\n";
    const auto add = [&out](const std::string& title, const std::string& text) {
        out += "\n==== " + title + " ====\n" + text;
        if (out.back() != '\n') out += '\n';
    };
    add("What happened", description.empty() ? "(not described)" : description);
    for (const Section& section : sections)
        if (!section.text.empty()) add(section.title, section.text);
    return out;
}

std::string JsonText(std::string_view text) {
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size();) {
        const auto at = [&text](std::size_t where) { return where < text.size() ? static_cast<unsigned char>(text[where]) : 0u; };
        const unsigned first = at(i);
        // How many bytes this letter has, or none if it isn't UTF-8.
        std::size_t length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xF0 && first < 0xF5 ? 4 : 0;
        for (std::size_t j = 1; j < length; ++j)
            if ((at(i + j) & 0xC0) != 0x80) length = 0;
        if ((first == 0xE0 && at(i + 1) < 0xA0) || (first == 0xED && at(i + 1) > 0x9F) || (first == 0xF0 && at(i + 1) < 0x90) || (first == 0xF4 && at(i + 1) > 0x8F)) length = 0;
        if (length == 0) {
            out += '?';
            ++i;
            continue;
        }
        if (first == '"' || first == '\\') out += '\\';
        if (first == '\n') out += "\\n";
        else if (first < 0x20) out += ' ';
        else out += text.substr(i, length);
        i += length;
    }
    return out + '"';
}

std::string ReportNumber(std::string_view answer) {
    constexpr std::string_view kKey = "\"number\":\"";
    const std::size_t at = answer.find(kKey);
    if (at == std::string_view::npos) return {};
    const std::string_view number = answer.substr(at + kKey.size(), 6);
    const bool good = number.size() == 6 && std::all_of(number.begin(), number.end(), [](char c) { return (c >= '2' && c <= '9') || (c >= 'A' && c <= 'Z'); });
    return good ? std::string(number) : std::string{};
}

} // namespace ReportText
