// Writes the pictures of all event squares to standard output, with those that cost something below. See event_squares.sh.
#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "fs_event_art.h"

int main(int argc, char** argv) {
    const int size = argc > 1 ? std::max(8, std::atoi(argv[1])) : 128;
    constexpr int kinds = 8;
    FsIconArt::Picture all(size * kinds, size * 2);
    for (int i = 0; i < kinds * 2; ++i)
        FsIconArt::Place(all, FsEventArt::Draw({static_cast<boardfile::EventKind>(i % kinds), i >= kinds}, size), i % kinds * size, i / kinds * size);
    std::printf("P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", all.width, all.height);
    std::fwrite(all.rgba.data(), 1, all.rgba.size(), stdout);
}
