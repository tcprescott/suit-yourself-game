// The event arcade_setting: how an arcade game is made up, asked as it opens and before anything is shown.
// Addresses are Fortune Street USA's (ST7E01 rev 0).
#include "fs_mod_arcade.h"

#include <algorithm>
#include <array>
#include <string>

#include "fs_mods_shared.h"
#include "memory.h"

namespace FsMods::MemoryBlock {
namespace {
// Memory Block has four sets of six blocks for each kind of rules. A block is two bytes: what is in it, and 0 for a small
// block or 1 for a large one. Computer players choose among the blocks of one size, which another table gives for each set.
constexpr uint32_t kStandardSets = 0x80474B60u, kEasySets = 0x80474B74u, kSafeSizes = 0x80416C50u;
constexpr uint32_t kDrawnSet = 6;
constexpr uint32_t kOurSet = 3;             // the one that mods' blocks are written to
constexpr std::size_t kBlocks = 6;
enum Content : uint8_t { kStocks, kCard, kCash, kShopValues, kBowser };
struct Block { uint8_t content, size; };
using Set = std::array<Block, kBlocks>;

uint32_t SetAddress(bool easy, uint32_t set) { return Memory::Read32((easy ? kEasySets : kStandardSets) + set * 4); }

Set ReadSet(uint32_t at) {
    Set set{};
    for (std::size_t i = 0; i < kBlocks; ++i) set[i] = {Memory::Read8(at + i * 2), Memory::Read8(at + i * 2 + 1)};
    return set;
}

void WriteSet(uint32_t at, const Set& set) {
    for (std::size_t i = 0; i < kBlocks; ++i) {
        Memory::Write8(at + i * 2, set[i].content);
        Memory::Write8(at + i * 2 + 1, set[i].size);
    }
}
} // namespace

void Change(uint32_t drawn) {
    // The game's own last set, for when no mod changes it any more.
    static const std::array<Set, 2> originals{ReadSet(SetAddress(false, kOurSet)), ReadSet(SetAddress(true, kOurSet))};
    static const uint32_t originalSize = Memory::Read32(kSafeSizes + kOurSet * 4);
    const bool easy = Memory::Read32(kEasyRules) != 0;
    const uint32_t ours = SetAddress(easy, kOurSet);
    WriteSet(ours, originals[easy ? 1 : 0]);
    Memory::Write32(kSafeSizes + kOurSet * 4, originalSize);

    auto* host = Listeners("arcade_setting");
    const uint32_t player = Memory::Read32(kCurrentPlayer), set = Memory::Read8(drawn + kDrawnSet);
    if (host == nullptr || player >= kPlayerCount || set > kOurSet) return;
    const Set before = ReadSet(SetAddress(easy, set));
    const auto count = [&before](Content content) {
        return static_cast<int32_t>(std::count_if(before.begin(), before.end(), [content](const Block& block) { return block.content == content; }));
    };
    const auto ask = [host, player](const char* name, int32_t number, int32_t high) {
        return host->number("arcade_setting", {scripting::Player{static_cast<int>(player)}, std::string(name)}, number, 0, high);
    };

    const bool hinted = std::any_of(before.begin(), before.end(), [](const Block& block) { return block.size != 0; });
    struct Kind { const char* name; Content content; };
    constexpr std::array kKinds{Kind{"memory_block_bowsers", kBowser}, Kind{"memory_block_cards", kCard}, Kind{"memory_block_stocks", kStocks},
                                Kind{"memory_block_shop_values", kShopValues}};
    // Whatever is left over holds cash. What no longer fits is left out, the last kinds first.
    Set after;
    after.fill({kCash, 0});
    std::size_t used = 0;
    for (const Kind& kind : kKinds) {
        if (easy && kind.content == kStocks) continue;    // There are none in Easy Rules.
        const int32_t wanted = ask(kind.name, count(kind.content), kind.content == kBowser ? 5 : 6);
        for (int32_t i = 0; i < wanted && used < kBlocks; ++i) after[used++].content = kind.content;
    }
    const bool hint = ask("memory_block_hint", hinted ? 1 : 0, 1) != 0;
    WriteLog();
    for (Block& block : after) block.size = hint && block.content != kBowser ? 1 : 0;

    const auto same = [](const Set& one, const Set& other) {
        const auto sorted = [](Set all) {
            std::sort(all.begin(), all.end(), [](const Block& a, const Block& b) { return a.content != b.content ? a.content < b.content : a.size < b.size; });
            return all;
        };
        const Set a = sorted(one), b = sorted(other);
        return std::equal(a.begin(), a.end(), b.begin(), [](const Block& x, const Block& y) { return x.content == y.content && x.size == y.size; });
    };
    if (same(before, after)) return;
    WriteSet(ours, after);
    Memory::Write32(kSafeSizes + kOurSet * 4, hint ? 1 : 0);
    Memory::Write8(drawn + kDrawnSet, static_cast<uint8_t>(kOurSet));
}

} // namespace FsMods::MemoryBlock
