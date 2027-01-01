// What a script says about itself: the comment that it begins with. Ours all have one, and so do the examples.
#pragma once

#include <string>

namespace FsMods {
// In one line, or empty. `source` may be cut off anywhere, and may come from anybody.
inline std::string AboutIn(const std::string& source) {
    constexpr std::size_t kMost = 400;
    std::string about;
    std::size_t at = source.rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0;
    while (at < source.size() && about.size() < kMost) {
        std::size_t end = source.find('\n', at);
        if (end == std::string::npos) end = source.size();
        std::string line = source.substr(at, end - at);
        at = end + 1;
        const std::size_t first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) {
            if (about.empty()) continue;
            break;
        }
        // "--!strict" is for Luau, and "--[[" begins another kind of comment.
        if (line.compare(first, 3, "--!") == 0) continue;
        if (line.compare(first, 2, "--") != 0 || line.compare(first, 3, "--[") == 0) break;
        for (char& c : line) if (static_cast<unsigned char>(c) < ' ') c = ' ';
        const std::size_t from = line.find_first_not_of(" -", first), to = line.find_last_not_of(" -");
        if (from == std::string::npos) continue;    // a line of dashes
        about += (about.empty() ? "" : " ") + line.substr(from, to - from + 1);
    }
    if (about.size() > kMost) {
        std::size_t cut = kMost;
        while (cut > 0 && (static_cast<unsigned char>(about[cut]) & 0xC0) == 0x80) --cut;    // not within a letter
        about.resize(cut);
    }
    return about;
}
} // namespace FsMods
