#include <cstdio>

#include "mii/mii.h"

int main() {
    std::uint8_t bytes[mii::kMiiSize];
    while (std::fread(bytes, 1, sizeof bytes, stdin) == sizeof bytes) {
        const std::string why = mii::problem(mii::decode(bytes));
        std::puts(why.empty() ? "ok" : why.c_str());
    }
}
