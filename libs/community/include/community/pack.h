// Bytes made smaller, for what has to fit into a place of a fixed size.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace community {

// Raw deflate data (RFC 1951).
std::vector<std::uint8_t> pack(const std::vector<std::uint8_t>& bytes);

// What was packed, or nothing if this isn't deflate data that gives exactly `size` bytes.
std::optional<std::vector<std::uint8_t>> unpack(const std::uint8_t* packed, std::size_t packedSize, std::size_t size);

} // namespace community
