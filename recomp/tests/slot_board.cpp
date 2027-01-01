// Writes the prize board of Round the Blocks with other amounts to standard output. See slot_board.sh.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "../runtime/third_party/nanosvg/nanosvg.h"
#include "../runtime/third_party/nanosvg/nanosvgrast.h"

#include "fs_slot_board.h"

int main(int argc, char** argv) {
    if (argc < 4) return 1;
    FILE* file = std::fopen(argv[1], "rb");
    std::vector<uint8_t> game(FsSlotBoard::kWidth * FsSlotBoard::kHeight / 2);
    if (file == nullptr || std::fseek(file, std::strtol(argv[2], nullptr, 0), SEEK_SET) != 0 || std::fread(game.data(), 1, game.size(), file) != game.size()) return 1;
    const auto kind = std::strcmp(argv[3], "easy") == 0 ? FsSlotBoard::Kind::Easy : FsSlotBoard::Kind::Standard;
    const FsSlotBoard::Rows rows{{{argc > 4 ? argv[4] : "1234G", 40}, {"", 2}, {"9", 10}, {"", 100}, {argc > 5 ? argv[5] : "567890G", 35}}};
    const auto picture = FsSlotBoard::Draw(game.data(), kind, rows, 3);
    std::printf("P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", FsSlotBoard::kWidth * 3, FsSlotBoard::kHeight * 3);
    std::fwrite(picture.data(), 1, picture.size(), stdout);
}
