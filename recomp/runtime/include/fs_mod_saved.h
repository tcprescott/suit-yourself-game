// What mods keep for a match, and how it is written in the bytes of a saved match. See fs_mod_memory.h, which does it
// in the game. It knows nothing of the game, so tools/modcheck/copies.cpp can try it with two copies of a match.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>

namespace FsModMemory {

// Where it is in those bytes: for each of the three parts, `size` bytes.
struct Parts {
    std::size_t first, apart, size, count;
};
constexpr Parts kParts{0x124 + 4 * 0x4B0 + 0x3C, 0x4B0, 0x400, 3};

constexpr std::uint32_t kMagic = 0x4D4F4453u;   // "MODS", the seed, the last turn that mods were told of, and then pairs of a key and its number
constexpr std::uint32_t kFirstPair = 3;
constexpr std::uint32_t kWords = static_cast<std::uint32_t>(kParts.size * kParts.count / 4);
constexpr std::size_t kMostNumbers = (kWords - kFirstPair) / 2;     // what fits, for all mods together
constexpr std::uint32_t kSwitchedOff = kWords - 1;  // the word that the pairs leave: in online matches, the mods that are off
static_assert(kMostNumbers == 382 && kFirstPair + kMostNumbers * 2 <= kSwitchedOff);

// Where a word of ours is in the bytes.
constexpr std::uint32_t At(std::uint32_t word) {
    const auto each = static_cast<std::uint32_t>(kParts.size / 4);
    return static_cast<std::uint32_t>(kParts.first + word / each * kParts.apart) + word % each * 4;
}

struct Kept {
    std::uint32_t seed = 0;
    std::int32_t told = 0;                          // the last turn that has begun, from 1
    std::map<std::uint32_t, std::int32_t> numbers;  // in order, so that every PC writes the same bytes

    std::optional<std::int32_t> Recall(std::uint32_t key) const {
        const auto found = numbers.find(key);
        return found == numbers.end() ? std::nullopt : std::optional(found->second);
    }
    // Returns false when there is no room. No value forgets the number.
    bool Remember(std::uint32_t key, std::optional<std::int32_t> value) {
        if (!value) numbers.erase(key);
        else if (numbers.size() >= kMostNumbers && !numbers.contains(key)) return false;
        else numbers[key] = *value;
        return true;
    }

    // `write(at, word)` takes each word and where it goes.
    template <class Write> void WriteTo(Write write) const {
        write(At(0), kMagic);
        write(At(1), seed);
        write(At(2), static_cast<std::uint32_t>(told));
        std::uint32_t word = kFirstPair;
        for (const auto& [key, value] : numbers) {
            write(At(word++), key);
            write(At(word++), static_cast<std::uint32_t>(value));
        }
        while (word < kWords) write(At(word++), 0u);
    }
    // `read(at)` gives a word. Nothing if the match had no mods.
    template <class Read> static std::optional<Kept> ReadFrom(Read read) {
        if (read(At(0)) != kMagic) return std::nullopt;
        Kept kept{read(At(1)), static_cast<std::int32_t>(read(At(2))), {}};
        for (std::uint32_t word = kFirstPair; word + 1 < kWords; word += 2)
            if (const std::uint32_t key = read(At(word)); key != 0) kept.numbers[key] = static_cast<std::int32_t>(read(At(word + 1)));
        return kept;
    }
};

} // namespace FsModMemory
