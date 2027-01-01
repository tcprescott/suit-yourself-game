// Every board here is built in code, so no game or community files are needed.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <random>

#include "boardfile/event_cards.h"
#include "boardfile/autopath.h"
#include "boardfile/check.h"
#include "boardfile/edit.h"
#include "boardfile/io.h"
#include "boardfile/media.h"
#include "boardfile/shops.h"

using namespace boardfile;

static int failures = 0;
#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++failures;                                                    \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                  \
    } while (0)

// The ring has no suits, which is all that is wrong with it.
static bool onlySuitsMissing(const std::vector<Issue>& issues) {
    return issues.size() == 1 && issues[0].code == IssueCode::MissingSuit;
}

// A ring of a bank and `shops` shops, in districts of 4.
static Board ring(int shops = 12) {
    Board b;
    const int n = shops + 1;
    for (int i = 0; i < n; ++i) {
        Square s;
        s.type = i == 0 ? SquareType::Bank : SquareType::Property;
        s.x = static_cast<std::int16_t>(i % 2 * 64);
        s.y = static_cast<std::int16_t>(std::min(i, n - i) * 64);
        const auto prev = static_cast<std::uint8_t>((i + n - 1) % n);
        const auto next = static_cast<std::uint8_t>((i + 1) % n);
        s.waypoints[0] = {prev, {next, kNoSquare, kNoSquare}};
        s.waypoints[1] = {next, {prev, kNoSquare, kNoSquare}};
        if (i > 0) {
            s.param = static_cast<std::uint8_t>((i - 1) / 4);
            s.value = 200;
            s.price = 30;
            s.shopModel = 20;
        }
        b.squares.push_back(s);
    }
    return b;
}

static int count(const std::vector<Issue>& issues, IssueCode code) {
    return static_cast<int>(std::count_if(issues.begin(), issues.end(),
                                          [&](const Issue& i) { return i.code == code; }));
}

static void put(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t value, int bytes = 4) {
    for (int i = 0; i < bytes; ++i) out[at + i] = static_cast<std::uint8_t>(value >> (bytes - 1 - i) * 8);
}

static void put(std::vector<std::uint8_t>& out, std::size_t at, const std::string& text) {
    std::copy(text.begin(), text.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
}

static void testMusicFiles() {
    std::vector<std::uint8_t> m(0x100 + 2 * 0x40);    // two channels with one block of 0x40 bytes each
    put(m, 0, "RSTM");
    put(m, 4, 0xFEFF, 2);
    put(m, 0x10, 0x40);
    put(m, 0x40, "HEAD");
    put(m, 0x44, 0x80);
    put(m, 0x4C, 0x18);
    const std::size_t info = 0x60;
    put(m, info, 0x02010200);
    put(m, info + 4, 32000, 2);
    put(m, info + 12, 100);
    put(m, info + 16, 0x100);
    put(m, info + 20, 1);
    put(m, info + 24, 0x2000);
    put(m, info + 40, 0x40);
    CHECK(checkMusic(m, m.size()).empty());
    CHECK(!checkMusic(m, m.size() - 1).empty());
    CHECK(!checkMusic({}, 0).empty());
    const auto broken = [&](std::size_t at, std::uint32_t value) {
        auto copy = m;
        put(copy, at, value);
        return !checkMusic(copy, copy.size()).empty();
    };
    CHECK(broken(0, 0));                      // another kind of file
    CHECK(broken(0x10, 0xFFFFFFF0));          // the header outside the file
    CHECK(broken(0x4C, 0xFFFFFFF0));
    CHECK(broken(info, 0x02010000));          // no channels
    CHECK(broken(info + 8, 100));             // loops from its end
    CHECK(broken(info + 20, 0xFFFFFFFF));     // more blocks than there are
    CHECK(broken(info + 24, 0x4000));
    for (std::size_t size = 0; size < 0xC0; ++size) {
        auto copy = m;
        copy.resize(size);
        CHECK(!checkMusic(copy, size).empty());
    }
}

static void testBackgroundFiles() {
    // A BRRES file with one folder of models, which holds one model.
    std::vector<std::uint8_t> b(0xA0);
    put(b, 0, "bres");
    put(b, 12, 0x10, 2);
    const std::size_t root = 0x18, models = root + 0x28, texts = 0x80;
    put(b, root + 4, 1);
    put(b, root + 0x18 + 8, static_cast<std::uint32_t>(texts - root));
    put(b, root + 0x18 + 12, static_cast<std::uint32_t>(models - root));
    put(b, models + 4, 1);
    put(b, models + 0x18 + 8, static_cast<std::uint32_t>(texts + 0x10 - models));
    put(b, texts, "3DModels(NW4R)");
    put(b, texts + 0x10, "sky");
    const std::string scene = "Root:\r\n  Filename: sky.rmdl\r\n  Filename: sky.rcha\r\n";
    CHECK(checkBackground(b, scene).empty());
    CHECK(checkBackground(b, scene + "  Filename: sea.rmdl") == "Its .cmpres file does not have the model sea.");
    CHECK(!checkBackground(b, "").empty());
    CHECK(hasModel(b, "sky") && !hasModel(b, "sea") && !hasModel({}, "sky"));
    CHECK(!checkBackground({}, scene).empty());

    std::vector<std::uint8_t> packed = {0x11, 0xA0, 0, 0};    // the same, as plain bytes in the packed format
    for (std::size_t i = 0; i < b.size(); ++i) {
        if (i % 8 == 0) packed.push_back(0);
        packed.push_back(b[i]);
    }
    CHECK(unpack(packed, 0x1000) == b);
    CHECK(checkBackground(packed, scene).empty());
    CHECK(unpack(packed, 0x9F).empty());
    packed.pop_back();
    CHECK(unpack(packed, 0x1000).empty());
    CHECK(unpack({0x10, 6, 0, 0, 0x40, 'a', 0x20, 0x00}, 100) == std::vector<std::uint8_t>(6, 'a'));
    CHECK(unpack({0x10, 6, 0, 0, 0x80, 0x20, 0x00}, 100).empty());    // copies from before the start
}

static void testKnownBytes() {
    Board b;
    b.initialCash = 0x1234;
    b.loopMode = LoopMode::Vertical;
    b.editor.version = 0;
    Square s;
    s.type = SquareType::Bank;
    s.x = -64;
    s.waypoints[3] = {1, {2, 3, 4}};
    s.param = 0xAB;
    s.price = 0x0102;
    b.squares.push_back(s);
    const auto w = writeBoard(b);
    CHECK(w.ok());
    CHECK(w.bytes.size() == 0x60);
    const auto& d = w.bytes;
    CHECK(d[0] == 'I' && d[1] == '4' && d[2] == 'D' && d[3] == 'T');
    CHECK(d[6] == 0 && d[7] == 0x60);
    CHECK(d[0x10] == 'I' && d[0x17] == 0x20);
    CHECK(d[0x20] == 0x12 && d[0x21] == 0x34);
    CHECK(d[0x2B] == 2);
    CHECK(d[0x32] == 'P' && d[0x33] == 'L' && d[0x37] == 0x30);
    CHECK(d[0x3D] == 1);
    CHECK(d[0x41] == 1 && d[0x42] == 0xFF && d[0x43] == 0xC0);
    CHECK(d[0x54] == 1 && d[0x57] == 4);
    CHECK(d[0x58] == 0xAB && d[0x5C] == 1 && d[0x5D] == 2);
}

static void testRoundTrip() {
    for (std::uint32_t version = 0; version <= 4; ++version) {
        Board b = ring();
        b.editor.version = version;
        if (version >= 1) b.squares[3].autopathTurns = 0x0123456789ABCDEF;
        if (version >= 2) b.editor.autopathRange = 80;
        if (version >= 3) b.editor.advancedAutopath = 1;
        if (version > 3) {
            b = ring(); // fields of an unknown version are not written
            b.editor.version = version;
        }
        b.reserved08 = 42;
        b.squares[2].reserved1E = 204;
        b.trailing = {9, 8, 7};
        const auto w = writeBoard(b);
        const ReadResult r = readBoard(w.bytes);
        CHECK(r.board.has_value());
        CHECK(r.notes.size() == (version > 3 ? 1u : 0u));
        if (r.board) CHECK(*r.board == b);
    }
}

static void testBadFiles() {
    const auto good = writeBoard(ring()).bytes;
    const std::size_t gameSize = gameDataSize(13);
    for (std::size_t n = 0; n < good.size(); ++n) {
        const ReadResult r = readBoard(good.data(), n);
        CHECK(r.board.has_value() == (n >= gameSize));
        CHECK(r.board ? !r.notes.empty() : !r.error.empty());
    }
    for (std::size_t at : {0x00, 0x10, 0x30}) {
        auto bad = good;
        bad[at] ^= 1;
        CHECK(!readBoard(bad).board);
    }
    auto wrongSize = good;
    wrongSize[7] ^= 1;
    const ReadResult r = readBoard(wrongSize);
    CHECK(r.board && r.notes.size() == 1);
    if (r.board) CHECK(writeBoard(*r.board).bytes == good);

    // Random damage must never crash the reader or the checker.
    std::mt19937 rng(1);
    for (int i = 0; i < 20000; ++i) {
        auto bad = good;
        for (int k = 0; k < 8; ++k) bad[rng() % bad.size()] = static_cast<std::uint8_t>(rng());
        bad.resize(rng() % (bad.size() + 1));
        if (const ReadResult f = readBoard(bad); f.board) {
            checkBoard({*f.board, ring()}, i % 2 ? Limits::csmm() : Limits{});
        }
    }
    CHECK(!readBoardFile("does-not-exist.frb").board);
}

static void testFiles() {
    const std::string path =
        (std::filesystem::temp_directory_path() / "boardfile_test.frb").string();
    CHECK(writeBoardFile(ring(), path).empty());
    CHECK(writeBoardFile(ring(8), path).empty()); // overwrites
    const ReadResult r = readBoardFile(path);
    CHECK(r.board && *r.board == ring(8));
    std::filesystem::remove(path);
    CHECK(!writeBoardFile(ring(), "no-such-folder/x.frb").empty());
}

static void expect(IssueCode code, Severity severity, const std::function<void(Board&)>& change,
                   const Limits& limits = {}) {
    Board b = ring();
    change(b);
    const auto issues = checkBoard(b, limits);
    const bool found = std::any_of(issues.begin(), issues.end(), [&](const Issue& i) {
        return i.code == code && i.severity == severity;
    });
    if (!found) std::printf("missing issue: %s\n", issueCodeName(code));
    CHECK(found);
}

static void testChecks() {
    const auto E = Severity::Error;
    const auto W = Severity::Warning;
    const auto I = Severity::Info;
    CHECK(onlySuitsMissing(checkBoard(ring())));
    CHECK(count(checkBoard(std::vector<Board>{}), IssueCode::NoLayouts) == 1);

    expect(IssueCode::TooFewSquares, E, [](Board& b) { b.squares.resize(2); });
    expect(IssueCode::TooManySquares, E, [](Board& b) { b.squares.resize(88); });
    expect(IssueCode::TooManySquares, E, [](Board& b) { b.squares.resize(129); },
           Limits{}.withBigBoardFixes());
    expect(IssueCode::BadDiceRoll, E, [](Board& b) { b.maxDiceRoll = 10; });
    expect(IssueCode::BadDiceRoll, E, [](Board& b) { b.maxDiceRoll = 3; });
    expect(IssueCode::AmountTooLarge, E, [](Board& b) { b.targetAmount = 40000; });
    expect(IssueCode::AmountTooLarge, E, [](Board& b) { b.squares[1].value = 32768; });
    expect(IssueCode::BadLoopMode, E, [](Board& b) { b.loopMode = static_cast<LoopMode>(3); });
    expect(IssueCode::UnknownSquareType, W,
           [](Board& b) { b.squares[1].type = static_cast<SquareType>(0x24); });
    expect(IssueCode::UnknownSquareType, E,
           [](Board& b) { b.squares[1].type = static_cast<SquareType>(0x38); });
    expect(IssueCode::NoBank, W, [](Board& b) { b.squares[0].type = SquareType::Venture; });
    expect(IssueCode::StartIsNotBank, W,
           [](Board& b) { std::swap(b.squares[0].type, b.squares[1].type); });
    expect(IssueCode::BadDistrict, E, [](Board& b) { b.squares[1].param = 12; });
    expect(IssueCode::EmptyDistrict, W, [](Board& b) {
        for (Square& s : b.squares) if (s.param == 1) s.param = 2;
    });
    expect(IssueCode::TooManyShops, E, [](Board& b) {
        for (Square& s : b.squares) s.param = 0;
    });
    expect(IssueCode::MissingSquare, E,
           [](Board& b) { b.squares[1].waypoints[0].destinations[1] = 13; });
    expect(IssueCode::TooManyDestinations, E, [](Board& b) {
        b.squares[1].waypoints[0].destinations = {3, 4, 5};
        b.squares[1].waypoints[1].destinations = {6, 7, 8};
    });
    expect(IssueCode::DuplicateEntry, W,
           [](Board& b) { b.squares[1].waypoints[2] = b.squares[1].waypoints[0]; });
    expect(IssueCode::UnusedDestinations, W,
           [](Board& b) { b.squares[1].waypoints[2].destinations[0] = 2; });
    expect(IssueCode::DeadEnd, W, [](Board& b) { b.squares[1].waypoints[2].entry = 5; });
    expect(IssueCode::DeadEnd, E, [](Board& b) {    // players come this way
        for (Waypoint& w : b.squares[1].waypoints) if (w.entry == 0) w.destinations = {kNoSquare, kNoSquare, kNoSquare};
    });
    expect(IssueCode::DeadEnd, E, [](Board& b) {    // nobody can leave the start
        for (Waypoint& w : b.squares[0].waypoints) w.destinations = {kNoSquare, kNoSquare, kNoSquare};
    });
    expect(IssueCode::FarAway, I, [](Board& b) { b.squares[1].x = 1000; });
    expect(IssueCode::BadWarpTarget, W, [](Board& b) {
        b.squares[1].type = SquareType::BackStreetA;
        b.squares[1].param = 200;
    });
    expect(IssueCode::BadWarpTarget, W, [](Board& b) {
        b.squares[1].type = SquareType::OneWayAlleyDoorA;
        b.squares[1].param = 200;
    });
    expect(IssueCode::BadLiftTarget, E, [](Board& b) {
        b.squares[1].type = SquareType::LiftStart;
        b.squares[1].param = 2;
    });

    const auto twoShops = [](Board& b) { b.squares[1].param = b.squares[2].param = 1; };
    expect(IssueCode::TooFewShops, E, twoShops);
    Board small = ring();
    twoShops(small);
    CHECK(onlySuitsMissing(checkBoard(small, Limits::csmm())));

    const auto event = [](Board& b) {
        b.squares[1].type = SquareType::Event;
        b.squares[1].param = 5;
    };
    expect(IssueCode::EventSquareUnsupported, E, event);
    Board events = ring();
    event(events);
    CHECK(!hasErrors(checkBoard(events, Limits::csmm())));
    events.squares[1].param = 129;
    CHECK(count(checkBoard(events, Limits::csmm()), IssueCode::BadVentureCard) == 1);

    // 6 shops are fine, a 7th is not shown, 8 need a fix, and 9 never work.
    const Limits fixed = Limits{}.withBigBoardFixes();
    for (int shops = 6; shops <= 9; ++shops) {
        Board b = ring(shops + 3);
        for (int i = 0; i < shops + 4; ++i) b.squares[i].param = i > shops;
        const auto plain = checkBoard(b);
        CHECK(count(plain, IssueCode::ShopsNotShown) == (shops == 7));
        CHECK(count(plain, IssueCode::TooManyShops) == (shops >= 8));
        CHECK(hasErrors(checkBoard(b, fixed)) == (shops == 9));
    }

    // Easy rules have no districts.
    Board oneDistrict = ring();
    for (Square& s : oneDistrict.squares) s.param = 0;
    CHECK(onlySuitsMissing(checkBoard(oneDistrict, {}, RuleSet::Easy)));
    // With Standard Rules, one district freezes the game.
    CHECK(count(checkBoard(oneDistrict), IssueCode::TooFewDistricts) == 1);

    Board noShops = ring();
    for (Square& s : noShops.squares)
        if (s.type == SquareType::Property) s.type = SquareType::Arcade;
    CHECK(count(checkBoard(noShops), IssueCode::NoShops) == 1);
    CHECK(count(checkBoard(noShops), IssueCode::TooFewDistricts) == 0);
    CHECK(count(checkBoard(noShops, Limits::csmm(), RuleSet::Easy), IssueCode::NoShops) == 1);
}

static void testLayouts() {
    Board b = ring();
    b.squares[1].type = SquareType::Switch;
    b.squares[1].param = 0;
    using Boards = std::vector<Board>;
    CHECK(onlySuitsMissing(checkBoard(Boards{b, b})));
    CHECK(count(checkBoard(Boards{b}), IssueCode::SwitchCycleTooLong) == 1);
    CHECK(count(checkBoard(Boards{ring(), ring()}), IssueCode::NoSwitch) == 1);
    CHECK(count(checkBoard(Boards(5, b)), IssueCode::TooManyLayouts) == 1);
    b.squares[1].param = 5;
    CHECK(onlySuitsMissing(checkBoard(Boards(5, b), Limits::csmm())));

    b.squares[1].param = 4;
    CHECK(onlySuitsMissing(checkBoard(Boards(4, b))));
    CHECK(count(checkBoard(Boards(3, b)), IssueCode::SwitchCycleTooLong) == 3);
    b.squares[1].param = 3; // only CSMM can cycle through 3
    CHECK(count(checkBoard(Boards(3, b)), IssueCode::LayoutNeverUsed) == 1);
    CHECK(onlySuitsMissing(checkBoard(Boards(3, b), Limits::csmm())));
    CHECK(switchCycleLength(3, {}) == 2);
    CHECK(switchCycleLength(3, Limits::csmm()) == 3);
    CHECK(switchCycleLength(0, Limits::csmm()) == 2);

    Board other = b;
    other.initialCash = 5;
    other.squares.pop_back();
    const auto issues = checkBoard(Boards{b, other});
    CHECK(count(issues, IssueCode::LayoutSquareCountDiffers) == 1);
    CHECK(count(issues, IssueCode::LayoutSettingsIgnored) == 1);

    // 4 full layouts do not fit in the original game's memory.
    Board big = ring(127);
    big.squares[1].type = SquareType::Switch;
    const Limits fixed = Limits{}.withBigBoardFixes();
    CHECK(count(checkBoard(Boards(4, big), fixed), IssueCode::LayoutsTooLarge) == 1);
    CHECK(count(checkBoard(Boards(3, big), fixed), IssueCode::LayoutsTooLarge) == 0);
    big.squares.resize(126);
    CHECK(count(checkBoard(Boards(4, big), fixed), IssueCode::LayoutsTooLarge) == 0);
}

static Square at(int x, int y, SquareType type = SquareType::Venture) {
    Square s;
    s.x = static_cast<std::int16_t>(x * 64);
    s.y = static_cast<std::int16_t>(y * 64);
    s.type = type;
    return s;
}
using Way = std::array<std::uint8_t, 3>;
constexpr std::uint8_t kNone = kNoSquare;

static void testAutopath() {
    // 0 1 2
    // 3   4
    // 5 6 7
    Board b;
    for (const Square& s : {at(0, 0, SquareType::Bank), at(1, 0), at(2, 0), at(0, 1), at(2, 1),
                            at(0, 2), at(1, 2), at(2, 2)})
        b.squares.push_back(s);
    const Board empty = b;
    CHECK(count(checkBoard(b), IssueCode::NoPaths) == 8);
    autopath(b);
    CHECK(count(checkBoard(b), IssueCode::NoPaths) == 0);
    CHECK((b.squares[0].waypoints[0] == Waypoint{1, {3, kNone, kNone}}));
    CHECK((b.squares[0].waypoints[1] == Waypoint{3, {1, kNone, kNone}}));
    CHECK(b.squares[0].waypoints[2] == Waypoint{});

    // The other way agrees on a plain ring.
    Board turns = empty;
    CHECK(autopathByTurns(turns).empty());
    CHECK(turns == b);

    // Only what was asked for changes.
    Board some = empty;
    autopath(some, {4});
    CHECK(some.squares[4] == b.squares[4]);
    some.squares[4] = empty.squares[4];
    CHECK(some == empty);

    // A square in the middle joins all 4 sides, and corners are not cut.
    b.squares.push_back(at(1, 1));
    autopath(b);
    CHECK((b.squares[8].waypoints[3] == Waypoint{6, {1, 3, 4}}));
    CHECK((b.squares[1].waypoints[2] == Waypoint{8, {0, 2, kNone}}));

    // Turns that are switched off stay off, and are learned from the paths.
    b.squares[8].autopathTurns = std::uint64_t{1} << (0 * 8 + 1); // from north to south
    autopathByTurns(b);
    CHECK((b.squares[8].waypoints[0] == Waypoint{1, {6, kNone, kNone}}));
    CHECK(b.squares[8].waypoints[1] == Waypoint{});
    b.squares[8].autopathTurns = 0;
    learnTurns(b, {8});
    CHECK(b.squares[8].autopathTurns == std::uint64_t{1} << 1);

    // Alley ends are only for leaving, and never more than 4 squares connect.
    Board alley;
    alley.squares = {at(0, 0), at(1, 0, SquareType::OneWayAlleyEnd), at(2, 0)};
    autopath(alley);
    CHECK(alley.squares[0].waypoints[0].entry == 1);
    CHECK(alley.squares[1].waypoints[0] == Waypoint{});
    alley.squares[0].waypoints[0] = {2, {1, kNone, kNone}};
    CHECK(count(checkBoard(alley), IssueCode::EntersAlleyEnd) == 1);
    Board crowd;
    crowd.squares.push_back(at(0, 0));
    for (int i = 0; i < 12; ++i) crowd.squares.push_back(at(i % 2 ? 1 : -1, i % 3 - 1));
    autopath(crowd);
    CHECK(count(checkBoard(crowd), IssueCode::TooManyDestinations) == 0);

    Board none;
    autopath(none);
    autopathByTurns(none);
    CHECK(none.squares.empty());
}

static void testShops() {
    CHECK(findShopModel(98) && findShopModel(98)->value() == 980);
    CHECK(!findShopModel(60));
    Board b = ring(12);
    for (int i = 1; i <= 12; ++i) b.squares[i].value = 200;
    CHECK(assignShopModels(b).size() == 11); // one already had the best kind
    std::vector<int> used;
    int off = 0;
    for (int i = 1; i <= 12; ++i) {
        used.push_back(b.squares[i].shopModel);
        off += std::abs(b.squares[i].shopModel * 10 - 200);
        CHECK(findShopModel(b.squares[i].shopModel));
    }
    std::sort(used.begin(), used.end());
    CHECK(std::adjacent_find(used.begin(), used.end()) == used.end());
    CHECK(off == 360); // 0, then two each of 10 to 50, then 60
    CHECK(assignShopModels(b).empty());

    b.squares[3].shopModel = 0;
    ShopOptions unset;
    unset.onlyUnset = true;
    CHECK(assignShopModels(b, unset) == std::vector<int>{3});
    ShopOptions same;
    same.unique = false;
    assignShopModels(b, same);
    CHECK(std::all_of(b.squares.begin() + 1, b.squares.end(),
                      [](const Square& s) { return s.shopModel == 20; }));

    // More shops than kinds: each is used at least once.
    Board big = ring(127);
    ShopOptions random;
    random.pick = ShopPick::Random;
    random.seed = 7;
    assignShopModels(big, random);
    for (const ShopModel& m : shopModels()) {
        CHECK(std::any_of(big.squares.begin(), big.squares.end(),
                          [&](const Square& s) { return s.shopModel == m.id; }));
    }
}

static void testRepair() {
    Board b = ring();
    CHECK(repairWarps(b) == 0 && b == ring());
    b.squares[1].type = SquareType::BackStreetA;
    b.squares[1].param = 2;    // fine
    b.squares[2].type = SquareType::OneWayAlleyDoorD;
    b.squares[2].param = kNoSquare;
    b.squares[3].type = SquareType::BackStreetE;
    b.squares[3].param = static_cast<std::uint8_t>(b.squares.size());
    b.squares[3].waypoints = {};    // leads nowhere
    const int next = b.squares[2].waypoints[0].destinations[0];
    CHECK(repairWarps(b) == 2);
    CHECK(b.squares[1].param == 2 && b.squares[2].param == next && b.squares[3].param == 0);
    CHECK(count(checkBoard(b), IssueCode::BadWarpTarget) == 0);
}

static void testEditing() {
    Board b = ring(5);
    b.squares[2].type = SquareType::BackStreetA;
    b.squares[2].param = 5;
    b.squares[4].param = 3; // a district, not a square
    std::vector<Board> layouts{b, b};

    std::vector<Board> moved = layouts;
    renumberSquare(moved, 5, 1);
    CHECK(moved[0].squares[3].param == 1);
    CHECK(moved[1].squares[0].waypoints[0].entry == 1);
    CHECK(moved[0].squares[1].value == b.squares[5].value);
    renumberSquare(moved, 1, 5);
    CHECK(moved == layouts);
    renumberSquare(moved, 1, 99);
    CHECK(moved == layouts);

    removeSquares(layouts, {3, 5});
    CHECK(layouts[0] == layouts[1]);
    CHECK(layouts[0].squares.size() == 4);
    CHECK(layouts[0].squares[2].param == kNoSquare);
    CHECK(layouts[0].squares[3].param == 3);
    // Square 0 was reached from 5 and 1. Only the way from 1 is left.
    CHECK((layouts[0].squares[0].waypoints[0] == Waypoint{1, {kNone, kNone, kNone}}));
    CHECK(layouts[0].squares[0].waypoints[1] == Waypoint{});
}

// The ring with a square of each suit, and one of plain squares beside it that nothing leads to.
static Board twoRings() {
    Board b = ring();
    for (int i = 0; i < 4; ++i)
        b.squares[9 + i].type = static_cast<SquareType>(static_cast<int>(SquareType::Spade) + i);
    Board other = ring(5);
    for (Square& s : other.squares) {
        s.type = SquareType::Venture;
        s.x += 640;
        for (Waypoint& w : s.waypoints) {
            if (w.entry == kNone) continue;
            w.entry += 13;
            w.destinations[0] += 13;
        }
        b.squares.push_back(s);
    }
    return b;
}

static const Issue* find(const std::vector<Issue>& issues, IssueCode code) {
    const auto it = std::find_if(issues.begin(), issues.end(), [&](const Issue& i) { return i.code == code; });
    return it == issues.end() ? nullptr : &*it;
}

static void testWays() {
    using Boards = std::vector<Board>;
    const Limits csmm = Limits::csmm();
    Board good = twoRings();
    good.squares.resize(13);
    CHECK(checkBoard(good, csmm).empty());

    // The second ring: out of reach, then a trap, then fine again through a back street.
    Board b = twoRings();
    auto issues = checkBoard(b, csmm);
    const Issue* found = find(issues, IssueCode::OutOfReach);
    CHECK(found && found->square == 13 && found->message.find("13, 14, 15, 16, 17 and 18") != std::string::npos);
    CHECK(!find(issues, IssueCode::NoWayBack) && !hasErrors(issues));
    b.squares[7].type = SquareType::BackStreetA;
    b.squares[7].param = 14;
    issues = checkBoard(b, csmm);
    found = find(issues, IssueCode::NoWayBack);
    CHECK(found && found->square == 13 && !find(issues, IssueCode::OutOfReach));
    b.squares[16].type = SquareType::BackStreetB;
    b.squares[16].param = 2;
    issues = checkBoard(b, csmm);
    CHECK(!find(issues, IssueCode::NoWayBack) && !find(issues, IssueCode::OutOfReach));
    b.squares[16].param = 16;
    CHECK(count(checkBoard(b, csmm), IssueCode::WarpToItself) == 1);

    // The only bank is where nobody gets.
    b = twoRings();
    std::swap(b.squares[0].type, b.squares[15].type);
    issues = checkBoard(b, csmm);
    found = find(issues, IssueCode::BankOutOfReach);
    CHECK(found && found->square == 15 && !find(issues, IssueCode::NoWayBack));

    // Suits. One that changes stands for all of them, one that nobody can get to for none.
    b = twoRings();
    std::swap(b.squares[12].type, b.squares[13].type);
    found = find(issues = checkBoard(b, csmm), IssueCode::MissingSuit);
    CHECK(found && found->message.find("no club square") != std::string::npos);
    b.squares[12].type = SquareType::ChangeOfSuitSpade;
    CHECK(count(checkBoard(b, csmm), IssueCode::MissingSuit) == 0);

    // A switch leaves whoever is on square 5 without a way on, or a bank without a way there.
    good.squares[8].type = SquareType::Switch;
    good.squares[8].param = 2;
    Board other = good;
    other.squares[5].waypoints = {};
    for (const int i : {4, 6})
        for (Waypoint& w : other.squares[i].waypoints) {
            if (w.entry == 5) w.entry = static_cast<std::uint8_t>(10 - i);
            if (w.destinations[0] == 5) w.destinations[0] = static_cast<std::uint8_t>(10 - i);
        }
    issues = checkBoard(Boards{good, other}, csmm);
    found = find(issues, IssueCode::Stranded);
    CHECK(found && found->severity == Severity::Error && found->layout == 1 && found->square == 5);
    CHECK(count(issues, IssueCode::Stranded) == 1);
    good.squares[8].type = SquareType::Venture; // nobody can turn it any more
    CHECK(count(checkBoard(Boards{good, other}, csmm), IssueCode::Stranded) == 0);

    // A Magmalice ride into the second ring, which then only leads on from 14 to 15, and there back home.
    b = twoRings();
    b.squares[7].type = SquareType::LiftStart;
    b.squares[7].param = 14;
    for (int i = 13; i < 19; ++i) b.squares[i].waypoints = {};
    b.squares[14].type = SquareType::Magmalice;
    b.squares[14].param = 7;
    b.squares[14].waypoints[0] = {15, {13, kNone, kNone}};
    b.squares[15].waypoints[0] = {14, {8, kNone, kNone}};
    CHECK(!find(checkBoard(b, csmm), IssueCode::OutOfReach)); // the player walks one square further, to 15
    b.squares[14].liftMode = 1;                               // and here they stay
    issues = checkBoard(b, csmm);
    found = find(issues, IssueCode::OutOfReach);
    CHECK(found && found->square == 15);

    // Squares without a way on that take the player away, or that nobody can stop on.
    b = twoRings();
    for (int i = 13; i < 19; ++i) b.squares[i].waypoints = {};
    b.squares[7].type = SquareType::BackStreetA;
    b.squares[7].param = 14;
    CHECK(hasErrors(checkBoard(b, csmm)));
    for (const SquareType type : {SquareType::Cannon, SquareType::OneWayAlleyEnd, SquareType::Event}) {
        b.squares[14].type = type;
        b.squares[14].param = 5; // this card goes to a shop of the player's choice
        issues = checkBoard(b, csmm);
        CHECK(count(issues, IssueCode::Stranded) == 0);
        CHECK(count(issues, IssueCode::NoWayBack) == (type == SquareType::OneWayAlleyEnd));
    }
    b.squares[14].param = 54; // and this one asks for money first
    issues = checkBoard(b, csmm);
    CHECK(count(issues, IssueCode::Stranded) == 1 && count(issues, IssueCode::NoWayBack) == 0);
    b.squares[14].param = 60;
    CHECK(count(checkBoard(b, csmm), IssueCode::CardNeedsDistricts) == 0);
    CHECK(count(checkBoard(b, csmm, RuleSet::Easy), IssueCode::CardNeedsDistricts) == 1);
    CHECK(hasErrors(checkBoard(b, csmm, RuleSet::Easy)));

    // The second ring is part of the board in the other layout only.
    Board first = twoRings();
    first.squares[8].type = SquareType::Switch;
    first.squares[8].param = 2;
    Board second = first;
    second.squares[7].type = SquareType::BackStreetA;
    second.squares[7].param = 14;
    CHECK(count(checkBoard(Boards{first, second}, csmm), IssueCode::OutOfReach) == 0);
}

static void testEventCards() {
    CHECK(eventCard(1).kind == EventKind::Move);
    CHECK(eventCard(15).kind == EventKind::Gold && !eventCard(15).costs);
    CHECK(eventCard(41).kind == EventKind::Stocks && eventCard(41).costs);
    CHECK(eventCard(53).kind == EventKind::Warp);
    CHECK(eventCard(68).kind == EventKind::Arcade);
    CHECK(eventCard(103).kind == EventKind::Shops && eventCard(103).costs);
    CHECK(eventCard(124).kind == EventKind::Suits);
    CHECK(eventCard(128).kind == EventKind::Gold);
    for (const int none : {-1, 0, 28, 129, 255}) CHECK(eventCard(none).kind == EventKind::Other && !eventCard(none).costs);
}

int main() {
    testWays();
    testMusicFiles();
    testBackgroundFiles();
    testKnownBytes();
    testRoundTrip();
    testBadFiles();
    testFiles();
    testChecks();
    testLayouts();
    testAutopath();
    testShops();
    testRepair();
    testEditing();
    testEventCards();
    std::printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
    return failures ? 1 : 0;
}
