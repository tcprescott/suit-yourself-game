#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace community {

std::filesystem::path toPath(const std::string& utf8);
std::string toUtf8(const std::filesystem::path& path);

std::optional<std::string> readFile(const std::filesystem::path& path, std::uint64_t limit);
bool writeFile(const std::filesystem::path& path, const std::string& bytes);

// An empty folder that did not exist before, inside of `parent`. An empty path if it can't be made.
std::filesystem::path freshFolder(const std::filesystem::path& parent);
void removeQuietly(const std::filesystem::path& path);

// Whether a file from a stranger may have this name on every system. The name holds no folders.
bool isSafeFileName(const std::string& name);
std::string lowerExtension(const std::string& name); // ".png"

} // namespace community
