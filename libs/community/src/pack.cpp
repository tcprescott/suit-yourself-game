#include "community/pack.h"

#include <miniz.h>

namespace community {

std::vector<std::uint8_t> pack(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> out(bytes.size() + bytes.size() / 8 + 128);
    out.resize(tdefl_compress_mem_to_mem(out.data(), out.size(), bytes.data(), bytes.size(), TDEFL_MAX_PROBES_MASK));
    return out;
}

std::optional<std::vector<std::uint8_t>> unpack(const std::uint8_t* packed, std::size_t packedSize, std::size_t size) {
    std::vector<std::uint8_t> out(size + 1); // one more shows data that is too long
    const std::size_t got = tinfl_decompress_mem_to_mem(out.data(), out.size(), packed, packedSize, 0);
    if (got != size) return std::nullopt;
    out.resize(size);
    return out;
}

} // namespace community
