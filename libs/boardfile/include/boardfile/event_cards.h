// What the venture card of an event square is about, so that the square can show it.
#pragma once

#include <cstdint>

namespace boardfile {

enum class EventKind : std::uint8_t { Other, Gold, Warp, Move, Shops, Stocks, Suits, Arcade };

constexpr int kEventCards = 128;

struct EventCard {
    EventKind kind = EventKind::Other;
    bool costs = false; // it always takes something from the player who stops there
};

// `card` is the number of a venture card, 1 to 128. Any other number is Other, and costs nothing.
constexpr EventCard eventCard(int card) {
    // One letter for each card, ten to a row. A small letter marks a card that costs the player something.
    // G gold, W warp, M move or die, S shops, K stocks, U suits, A arcade, and - for the rest.
    constexpr char cards[] = "MMWGWWSMMM" //   1
                             "GSsgGSGsSS" //  11
                             "KSSssGG-UM" //  21
                             "SSSSKSSKUg" //  31
                             "kkggWgUssM" //  41
                             "MMWWMMWWKK" //  51
                             "KKKKSKKAKG" //  61
                             "SGSsSAKSSU" //  71
                             "MUWGGGMWUS" //  81
                             "--SUWWKS-U" //  91
                             "SGsgGUSSSG" // 101
                             "SGGGMGMGgg" // 111
                             "SGSUWSAG";  // 121
    static_assert(sizeof cards == kEventCards + 1, "one letter for each card");
    if (card < 1 || card > kEventCards) return {};
    switch (cards[card - 1]) {
    case 'G': return {EventKind::Gold, false};
    case 'g': return {EventKind::Gold, true};
    case 'W': return {EventKind::Warp, false};
    case 'M': return {EventKind::Move, false};
    case 'S': return {EventKind::Shops, false};
    case 's': return {EventKind::Shops, true};
    case 'K': return {EventKind::Stocks, false};
    case 'k': return {EventKind::Stocks, true};
    case 'U': return {EventKind::Suits, false};
    case 'A': return {EventKind::Arcade, false};
    default: return {};
    }
}

} // namespace boardfile
