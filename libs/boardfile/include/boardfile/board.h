// Data model for a Fortune Street board layout (.frb file).
// See docs/FORMAT.md for the byte layout and where each fact comes from.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace boardfile {

// Marks an unused waypoint entry or destination.
constexpr std::uint8_t kNoSquare = 0xFF;

enum class SquareType : std::uint16_t {
    Property = 0x00,
    Bank = 0x01,
    Venture = 0x02,
    Spade = 0x03,
    Heart = 0x04,
    Diamond = 0x05,
    Club = 0x06,
    ChangeOfSuitSpade = 0x07,
    ChangeOfSuitHeart = 0x08,
    ChangeOfSuitDiamond = 0x09,
    ChangeOfSuitClub = 0x0A,
    TakeABreak = 0x0B,
    Boon = 0x0C,
    Boom = 0x0D,
    Stockbroker = 0x0E,
    RollOn = 0x10,
    Arcade = 0x11,
    Switch = 0x12,
    Cannon = 0x13,
    BackStreetA = 0x14,
    BackStreetB = 0x15,
    BackStreetC = 0x16,
    BackStreetD = 0x17,
    BackStreetE = 0x18,
    OneWayAlleyDoorA = 0x1C,
    OneWayAlleyDoorB = 0x1D,
    OneWayAlleyDoorC = 0x1E,
    OneWayAlleyDoorD = 0x1F,
    LiftStart = 0x20, // also the start of a Magmalice ride
    Magmalice = 0x21,
    OneWayAlleyEnd = 0x22,
    LiftEnd = 0x23,
    Event = 0x2E, // community addition; the original game has no behavior for it
    VacantPlot = 0x30,
};

// English display name, or nullptr if the type has no known use.
const char* squareTypeName(SquareType type);

enum class LoopMode : std::uint16_t { None = 0, Both = 1, Vertical = 2 };

// When a player arrives from `entry`, they may continue to `destinations`.
struct Waypoint {
    std::uint8_t entry = kNoSquare;
    std::array<std::uint8_t, 3> destinations{kNoSquare, kNoSquare, kNoSquare};
};

struct Square {
    SquareType type = SquareType::Property;
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::uint16_t reserved06 = 0;
    std::array<Waypoint, 4> waypoints{};
    // Meaning depends on `type`: the district of a property or vacant plot, the
    // destination square of a warp, door or lift, the layout cycle length of a
    // switch, or the venture card number of an event square.
    std::uint8_t param = 0;
    std::uint8_t liftMode = 0;
    std::uint16_t value = 0;
    std::uint16_t price = 0;
    std::uint8_t reserved1E = 0;
    std::uint8_t shopModel = 0;

    // Fortune Avenue data, not read by the game: which turns auto-path may
    // create. Bit (from * 8 + to), with directions ordered N, S, W, E, NW, NE,
    // SW, SE. Saved when Board::editor.version >= 1.
    std::uint64_t autopathTurns = ~std::uint64_t{0};

    bool hasDistrict() const {
        return type == SquareType::Property || type == SquareType::VacantPlot;
    }
};

// Settings that Fortune Avenue stores after the squares. The game ignores them.
struct EditorData {
    std::uint32_t version = 3; // 0 means the file has no editor data
    std::uint16_t autopathRange = 64;
    std::uint16_t straightLineTolerance = 20;
    std::uint8_t advancedAutopath = 0;
};

struct Board {
    std::uint16_t initialCash = 1000;
    std::uint16_t targetAmount = 10000;
    std::uint16_t baseSalary = 100;
    std::uint16_t salaryIncrement = 100;
    std::uint16_t maxDiceRoll = 6;
    LoopMode loopMode = LoopMode::None;
    std::vector<Square> squares;
    EditorData editor;

    // Bytes with no known meaning, kept so that saving never loses data.
    std::uint64_t reserved08 = 0;
    std::uint64_t reserved18 = 0;
    std::uint32_t reserved38 = 0;
    std::uint16_t reserved3E = 0;
    std::vector<std::uint8_t> trailing;
};

bool operator==(const Waypoint& a, const Waypoint& b);
bool operator==(const Square& a, const Square& b);
bool operator==(const EditorData& a, const EditorData& b);
bool operator==(const Board& a, const Board& b);
inline bool operator!=(const Waypoint& a, const Waypoint& b) { return !(a == b); }
inline bool operator!=(const Square& a, const Square& b) { return !(a == b); }
inline bool operator!=(const EditorData& a, const EditorData& b) { return !(a == b); }
inline bool operator!=(const Board& a, const Board& b) { return !(a == b); }

} // namespace boardfile
