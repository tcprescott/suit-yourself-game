// Test mode: with FS_TEST_MATCH_STATE=1, opening "Other" in a match's menu takes the match apart and puts it together
// again (fs_match_state.h), and writes how that went to the log.
#include <algorithm>
#include <cstdlib>
#include <random>

#include "fs_big_saves.h"
#include "fs_guest.h"
#include "fs_match_state.h"
#include "runtime_log.h"

void MatchState::Test(CpuContext* ctx) {
    static const bool on = std::getenv("FS_TEST_MATCH_STATE") != nullptr;
    if (!on) return;
    int failed = 0;
    const auto check = [&](bool good, const char* what) {
        if (!good) ++failed, RT_LOG(RT_TAG_RUNTIME) << "Match state test: FAILED, " << what << std::endl;
    };
    const auto same = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, const char* what) {
        check(a == b, what);
        int shown = 0;
        for (size_t i = 0; i < std::min(a.size(), b.size()) && shown < 24; ++i)
            if (a[i] != b[i]) ++shown, RT_LOG(RT_TAG_RUNTIME) << std::hex << "  0x" << i << ": " << +a[i] << " and " << +b[i] << std::dec << std::endl;
    };
    const auto cash = [] { return Memory::Read32(FsGuest::kPlayers + 0x408); };    // the first player's
    const auto state = Take(ctx);
    const uint64_t hash = Hash(state);
    const uint32_t money = cash();
    check(!state.empty(), "the match can be taken");
    check(Problem(state).empty(), "a good state has no problem");
    check(Take(ctx) == state, "taking it twice gives the same");
    check(Restore(ctx, state), "a good state goes back");
    same(state, Take(ctx), "it is the same after going back");

    auto other = state;
    SetRandom(other, {1, 2, 3, 4});
    check(GetRandom(other) == Random{1, 2, 3, 4} && Hash(other) == hash, "random numbers are apart from the hash");
    constexpr size_t kCash = 0x124 + 0x43C;
    other = state;
    other[kCash + 3] ^= 0x55;
    check(Hash(other) != hash, "cash is in the hash");
    check(Restore(ctx, other) && cash() != money && Hash(Take(ctx)) == Hash(other), "other cash arrives");
    check(Restore(ctx, state) && cash() == money, "and the match comes back");

    // Damaged ones: each is either turned away or harmless.
    std::mt19937 random(1);
    int refused = 0, taken = 0;
    for (size_t size : {size_t{0}, size_t{3}, size_t{0x100}, state.size() - 1, state.size() + 1}) {
        other = state;
        other.resize(size);
        check(!Problem(other).empty() && !Restore(ctx, other), "a wrong size is turned away");
    }
    for (int i = 0; i < 2000; ++i) {
        other = state;
        for (int n = 0; n < 1 + i % 8; ++n) other[random() % other.size()] = static_cast<uint8_t>(random());
        if (Restore(ctx, other)) ++taken;
        else ++refused;
    }
    check(refused > 0, "damage is noticed");
    check(Restore(ctx, state), "a good state goes back after damaged ones");
    same(state, Take(ctx), "the match comes back after damaged ones");

    // A quick save, which has less room than a large board takes.
    constexpr uint32_t kRoom = 0x2FF0;
    const uint32_t place = FsGuest::New(ctx, kRoom);
    {
        const FsGuest::Stack stack(ctx);
        FsGuest::Call(ctx, 0x800837D0u, {FsGuest::kBoard, place, kRoom});    // SaveGame
        check(BigSaves::Finish(ctx, place, kRoom), "a quick save has room for the match");
        const uint32_t packed = Memory::Read32(place + 4);
        other = state;
        other[kCash + 3] ^= 0x55;
        check(Restore(ctx, other), "other cash arrives again");
        FsGuest::Call(ctx, 0x80083CB8u, {FsGuest::kBoard, place});    // LoadGame
        same(state, Take(ctx), "a quick save brings the match back");
        RT_LOG(RT_TAG_RUNTIME) << "Match state test: a quick save takes " << packed << " bytes" << std::endl;
        if (packed != state.size()) {
            int broken = 0;
            for (int i = 0; i < 200; ++i) {
                const uint8_t* bytes = Memory::GetPointer(place, kRoom);
                std::vector<uint8_t> damaged(bytes, bytes + kRoom);
                for (int n = 0; n < 3; ++n) damaged[0x2254 + random() % (packed - 0x2254)] = static_cast<uint8_t>(random());
                const auto match = BigSaves::Unpack(damaged);
                if (!match) ++broken;
                else check(match->size() == state.size(), "a damaged quick save keeps its size");
            }
            check(broken > 0, "damage of a packed quick save is noticed");
        }
    }
    FsGuest::Delete(ctx, place);
    check(Restore(ctx, state), "a good state goes back after the quick save");
    RT_LOG(RT_TAG_RUNTIME) << "Match state test: " << (failed == 0 ? "passed" : "FAILED") << ", " << state.size() << " bytes, "
                           << refused << " damaged ones turned away, " << taken << " harmless" << std::endl;
}
