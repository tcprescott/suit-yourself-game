// All of this was read in the game's code, and most of it was tried in the game.
#include "cards.h"

#include <algorithm>
#include <iterator>

#include "boardfile/check.h"

namespace boardfile {
namespace {

template <std::size_t N>
bool isOneOf(int card, const int (&cards)[N]) {
    return std::find(std::begin(cards), std::end(cards), card) != std::end(cards);
}

} // namespace

bool cardNeedsDistricts(int card) {
    // All but the last pick a district at random, and look for one forever. With 97 the player chooses one.
    constexpr int kCards[] = {16, 21, 31, 32, 37, 41, 42, 48, 49, 60, 63, 64, 97};
    return isOneOf(card, kCards);
}

bool cardLeadsTo(int card, SquareType type) {
    const int t = static_cast<int>(type);
    const bool ventureOrSuit = t >= 0x02 && t <= 0x0A;
    const bool never = t >= 0x1C && t <= 0x22;    // alley doors and ends, the start of a lift, Magmalice
    switch (card) {
    case 3: case 58: return !ventureOrSuit && !never;
    case 5: return t == 0x00 || (t >= 0x30 && t <= 0x37);
    case 6: return ventureOrSuit;
    case 57: return !never;
    case 83: return t < 0x14 || t >= 0x30;
    default: break;
    }
    const std::vector<SquareType> types = squaresForCard(card);
    return std::find(types.begin(), types.end(), type) != types.end();
}

bool cardAlwaysMoves(int card) {
    // Not 54 and 58, which cost money, nor 83, which moves the others half of the time.
    constexpr int kCards[] = {3, 5, 6, 45, 53, 57, 125};
    return isOneOf(card, kCards);
}

std::vector<SquareType> squaresForCard(int card) {
    switch (card) {
    case 45: return {SquareType::TakeABreak, SquareType::Arcade};    // the die decides which
    case 53: case 54: return {SquareType::Bank};
    case 125: return {SquareType::Boon, SquareType::Arcade};
    default: return {};
    }
}

} // namespace boardfile
