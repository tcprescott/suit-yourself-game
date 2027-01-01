// When a texture pack changes the resolution, and when it must not. Needs neither the game nor WiiCompiled:
//   c++ -std=c++20 -I recomp/runtime/include recomp/tests/pack_resolution.cpp -o pack_resolution && ./pack_resolution
#include <cstdio>

#include "fs_pack_resolution.h"

using namespace FsPackResolution;

int main() {
    int failed = 0;
    const auto check = [&](const char* what, const State& got, const State& want) {
        if (got == want) return;
        ++failed;
        std::printf("FAILED: %s: %g \"%s\" instead of %g \"%s\"\n", what, got.scale, got.origin.c_str(), want.scale, want.origin.c_str());
    };
    for (const float raised : {0.0f, 2.0f}) {
        const State original{1.0f, ""}, up{raised, kRaised};
        check("a pack raises it", After(original, true, raised), up);
        check("another pack, or a restart, keeps it", After(up, true, raised), up);
        check("without a pack it goes back", After(up, false, raised), original);
        check("no pack, nothing to do", After(original, false, raised), original);
        for (const float own : {0.0f, 1.0f, 1.5f, 8.0f})
            for (const bool pack : {true, false})
                check("the player's choice stays", After({own, kChosen}, pack, raised), {own, kChosen});
        for (const float own : {1.5f, 3.0f, 8.0f}) {
            check("one from before this existed stays", After({own, ""}, true, raised), {own, ""});
            check("one changed by hand in Config.toml stays", After({own, kRaised}, false, raised), {own, ""});
        }
    }
    if (failed == 0) std::puts("ok");
    return failed != 0;
}
