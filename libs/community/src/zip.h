// Unpacks .zip files from strangers.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "community/worker.h"

namespace community {

struct ZipLimits {
    std::uint64_t bytes = 0; // unpacked, all together
    std::uint32_t files = 0;
};

// Asks `where` for each file in the archive, by its path there with "/" between folders: the file to write, or an
// empty path to leave it out. `where` has to make sure that the path is a good one. Returns an empty string on
// success, otherwise a sentence for the player. Files that were written stay after an error.
std::string unzip(const std::filesystem::path& archive, const ZipLimits& limits,
                  const std::function<std::filesystem::path(const std::string& name)>& where,
                  const std::atomic<bool>& cancel);

inline constexpr const char* kCancelled = "Cancelled.";

} // namespace community
