// Text from a mod, made safe for the game to draw.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace FsModText {

// The commands in a text, such as "<n>" for a new line. They tell the game what to draw or fill in.
inline std::vector<std::string_view> Commands(std::string_view text) {
    std::vector<std::string_view> found;
    for (std::size_t at = 0; (at = text.find('<', at)) != std::string_view::npos;) {
        const std::size_t end = text.find('>', at);
        if (end == std::string_view::npos) break;
        found.push_back(text.substr(at, end + 1 - at));
        at = end + 1;
    }
    return found;
}

// How many bytes the valid UTF-8 character at the start of `text` takes, or 0.
inline std::size_t CharacterSize(std::string_view text) {
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(text[i]); };
    const std::uint8_t first = byte(0);
    if (first < 0x80) return 1;
    const std::size_t size = first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3 : 0;   // the game has no longer ones
    if (size == 0 || text.size() < size) return 0;
    for (std::size_t i = 1; i < size; ++i)
        if ((byte(i) & 0xC0) != 0x80) return 0;
    if (first == 0xE0 && byte(1) < 0xA0) return 0;
    if (first == 0xED && byte(1) >= 0xA0) return 0;
    return size;
}

// Keeps the commands that the game's own text had, and new lines. Every other command, control character and
// broken byte is left out: the game trusts its own texts and would read past the end of a bad one.
inline std::string Clean(std::string_view original, std::string_view text) {
    const auto allowed = Commands(original);
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == '<') {
            const std::size_t end = text.find('>', at);
            if (end == std::string_view::npos) break;
            const std::string_view command = text.substr(at, end + 1 - at);
            bool known = command == "<n>";
            for (const auto& other : allowed) known = known || command == other;
            if (known) out += command;
            at = end + 1;
        } else if (text[at] == '\n') {
            out += "<n>";
            ++at;
        } else {
            const std::size_t size = CharacterSize(text.substr(at));
            const auto first = static_cast<std::uint8_t>(text[at]);
            if (size != 0 && first >= 0x20 && first != 0x7F && first != '>') out += text.substr(at, size);
            at += size == 0 ? 1 : size;
        }
    }
    return out;
}

}  // namespace FsModText
