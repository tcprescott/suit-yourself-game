#include "community/gzip.h"

#include <cstdint>

#include <miniz.h>

namespace community {

std::string Gzip(std::string_view text) {
    std::size_t size = 0;
    void* const packed = tdefl_compress_mem_to_heap(text.data(), text.size(), &size, TDEFL_DEFAULT_MAX_PROBES);
    if (packed == nullptr) return {};
    // No name, no time, and an unknown system.
    std::string out("\x1f\x8b\x08\0\0\0\0\0\0\xff", 10);
    out.append(static_cast<const char*>(packed), size);
    mz_free(packed);
    const auto crc = static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(text.data()), text.size()));
    for (const std::uint32_t number : {crc, static_cast<std::uint32_t>(text.size())})
        for (int shift = 0; shift < 32; shift += 8) out += static_cast<char>(number >> shift & 0xFF);
    return out;
}

} // namespace community
