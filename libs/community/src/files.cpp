#include "files.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <initializer_list>
#include <sstream>

namespace fs = std::filesystem;

namespace community {

fs::path toPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

std::string toUtf8(const fs::path& path) {
    const auto s = path.u8string();
    return std::string(s.begin(), s.end());
}

std::optional<std::string> readFile(const fs::path& path, std::uint64_t limit) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size > limit) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return std::nullopt;
    return bytes;
}

bool writeFile(const fs::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    out.close();
    return !out.fail();
}

fs::path freshFolder(const fs::path& parent) {
    std::error_code error;
    fs::create_directories(parent, error);
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int i = 0; i < 100; ++i) {
        const fs::path folder = parent / ("tmp" + std::to_string(now + i));
        if (fs::create_directory(folder, error) && !error) return folder;
    }
    return {};
}

void removeQuietly(const fs::path& path) {
    std::error_code error;
    if (!path.empty()) fs::remove_all(path, error);
}

std::string lowerExtension(const std::string& name) {
    const auto dot = name.rfind('.');
    std::string e = dot == std::string::npos ? "" : name.substr(dot);
    for (char& c : e)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return e;
}

bool isSafeFileName(const std::string& name) {
    if (name.empty() || name.size() > 120 || name.front() == '.' || name.front() == ' ' || name.back() == '.' || name.back() == ' ')
        return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7F || std::string("/\\:*?\"<>|").find(c) != std::string::npos)
            return false;
    std::string stem = name.substr(0, name.find('.'));
    for (char& c : stem)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    for (const char* taken : {"CON", "PRN", "AUX", "NUL"}) // names of devices on Windows
        if (stem == taken) return false;
    if (stem.size() == 4 && (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0) && stem[3] >= '0' && stem[3] <= '9') return false;
    return true;
}

} // namespace community
