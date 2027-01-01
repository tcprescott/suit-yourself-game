#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <string>

namespace boardfile {

// Paths in the public API are UTF-8 on every platform. C++20 deprecates the
// C++17 way to say so.
inline std::filesystem::path toPath(const std::string& utf8) {
#ifdef __cpp_char8_t
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::u8path(utf8);
#endif
}

inline std::string toUtf8(const std::filesystem::path& path) {
    const auto s = path.u8string();
    return std::string(s.begin(), s.end());
}

// Boards come from strangers, and these names are used to open files. Allowing
// only letters, digits, "_" and "-" keeps them inside the board's folder.
inline bool isSafeName(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c < 0x80 && std::isalnum(c)) || c == '_' || c == '-';
    });
}

// Writes to a temporary file first, so a failed save leaves the old file alone.
// Returns an empty string on success, otherwise the error.
std::string writeFile(const char* data, std::size_t size, const std::filesystem::path& target);

} // namespace boardfile
