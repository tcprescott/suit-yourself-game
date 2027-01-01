#include "boardfile/board.h"

#include <tuple>

namespace boardfile {

const char* squareTypeName(SquareType type) {
    switch (type) {
    case SquareType::Property: return "Property";
    case SquareType::Bank: return "Bank";
    case SquareType::Venture: return "Venture";
    case SquareType::Spade: return "Spade";
    case SquareType::Heart: return "Heart";
    case SquareType::Diamond: return "Diamond";
    case SquareType::Club: return "Club";
    case SquareType::ChangeOfSuitSpade: return "Change-of-suit (spade)";
    case SquareType::ChangeOfSuitHeart: return "Change-of-suit (heart)";
    case SquareType::ChangeOfSuitDiamond: return "Change-of-suit (diamond)";
    case SquareType::ChangeOfSuitClub: return "Change-of-suit (club)";
    case SquareType::TakeABreak: return "Take-a-break";
    case SquareType::Boon: return "Boon";
    case SquareType::Boom: return "Boom";
    case SquareType::Stockbroker: return "Stockbroker";
    case SquareType::RollOn: return "Roll on";
    case SquareType::Arcade: return "Arcade";
    case SquareType::Switch: return "Switch";
    case SquareType::Cannon: return "Cannon";
    case SquareType::BackStreetA: return "Back street A";
    case SquareType::BackStreetB: return "Back street B";
    case SquareType::BackStreetC: return "Back street C";
    case SquareType::BackStreetD: return "Back street D";
    case SquareType::BackStreetE: return "Back street E";
    case SquareType::OneWayAlleyDoorA: return "One-way alley door A";
    case SquareType::OneWayAlleyDoorB: return "One-way alley door B";
    case SquareType::OneWayAlleyDoorC: return "One-way alley door C";
    case SquareType::OneWayAlleyDoorD: return "One-way alley door D";
    case SquareType::LiftStart: return "Lift or Magmalice start";
    case SquareType::Magmalice: return "Magmalice";
    case SquareType::OneWayAlleyEnd: return "One-way alley end";
    case SquareType::LiftEnd: return "Lift end";
    case SquareType::Event: return "Event";
    case SquareType::VacantPlot: return "Vacant plot";
    }
    return nullptr;
}

bool operator==(const Waypoint& a, const Waypoint& b) {
    return a.entry == b.entry && a.destinations == b.destinations;
}

static auto fields(const Square& s) {
    return std::tie(s.type, s.x, s.y, s.reserved06, s.waypoints, s.param, s.liftMode, s.value,
                    s.price, s.reserved1E, s.shopModel, s.autopathTurns);
}
static auto fields(const EditorData& e) {
    return std::tie(e.version, e.autopathRange, e.straightLineTolerance, e.advancedAutopath);
}
static auto fields(const Board& b) {
    return std::tie(b.initialCash, b.targetAmount, b.baseSalary, b.salaryIncrement, b.maxDiceRoll,
                    b.loopMode, b.squares, b.editor, b.reserved08, b.reserved18, b.reserved38,
                    b.reserved3E, b.trailing);
}
bool operator==(const Square& a, const Square& b) { return fields(a) == fields(b); }
bool operator==(const EditorData& a, const EditorData& b) { return fields(a) == fields(b); }
bool operator==(const Board& a, const Board& b) { return fields(a) == fields(b); }

} // namespace boardfile
