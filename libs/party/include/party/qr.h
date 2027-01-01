// QR codes, for the address that phones open. Written from the standard (ISO/IEC 18004), without any library.
#pragma once

#include <string_view>
#include <vector>

namespace party {

struct Qr {
    int size = 0;               // squares on a side, without the empty border of 4 that a reader needs; 0: too long
    std::vector<bool> dark;     // row by row
    bool at(int x, int y) const { return dark[static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)]; }
};

// The smallest code that holds `text`, at most 213 bytes. It can still be read with 15% of it covered.
Qr makeQr(std::string_view text);

}    // namespace party
