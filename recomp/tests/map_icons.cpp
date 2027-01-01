// Writes the picture with all icons of the board map, as used in 16:9, to standard output. See map_icons.sh.
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "fs_map_art.h"

int main(int argc, char** argv) {
    const int scale = argc > 1 ? std::max(1, std::atoi(argv[1])) : 5;
    const FsMapArt::Sheet sheet{64, 132, 9, 12, 11, 14};
    const int scaleX = (scale * 12 + 8) / 9;
    const auto picture = FsMapArt::Draw(sheet, scaleX, scale);
    std::printf("P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", 64 * scaleX, 132 * scale);
    std::fwrite(picture.data(), 1, picture.size(), stdout);
}
