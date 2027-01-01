// Arcade games in an online match, where somebody chooses blindly: a block in the Memory Block game, a slime in the
// Slurpodrome. The game lays out everything before the choice, where a changed copy could look it up. So once everybody has
// chosen, all players draw again, and what was hidden is laid out anew from that. What they could see stays.
// See recomp/docs/arcade-games.md.
#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "abi_bridge.h"
#include "fs_guest.h"
#include "fs_online_arcade.h"
#include "fs_online_match.h"
#include "fs_shared_replay.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"
#include "runtime_log.h"

namespace OnlineArcade {
namespace Choice {
namespace {
bool g_decided = false;    // in this arcade game

uint32_t Word(const netplay::Hash& hash, std::size_t i) {
    return static_cast<uint32_t>(hash[i * 4]) << 24 | static_cast<uint32_t>(hash[i * 4 + 1]) << 16 | static_cast<uint32_t>(hash[i * 4 + 2]) << 8 | hash[i * 4 + 3];
}
float ReadFloat(uint32_t at) { return std::bit_cast<float>(Memory::Read32(at)); }
void WriteFloat(uint32_t at, float value) { Memory::Write32(at, std::bit_cast<uint32_t>(value)); }

// For tests: what was laid out before and after the choice.
template <typename Numbers>
void Trace(const char* what, const Numbers& numbers) {
    static const bool traces = std::getenv("FS_TEST_ONLINE_TRACE") != nullptr;
    if (!traces) return;
    std::string text;
    for (const auto number : numbers) text += ' ' + std::to_string(static_cast<int>(number));
    RT_LOG(RT_TAG_RUNTIME) << "Online: " << what << text << std::endl;
}

// True once the game may go on. `redraw` gets what was drawn.
template <typename Redraw>
bool Decide(Redraw redraw) {
    if (g_decided) return true;
    const bool online = OnlineMatch::Playing();
    const auto drawn = online ? OnlineMatch::ArcadeDrawn() : SharedReplay::ArcadeChoice();
    if (!drawn) return !online;
    g_decided = true;
    redraw(*drawn);
    return true;
}

// ---- Memory Block

constexpr uint32_t kSceneSystem = 0x2C, kSceneBlocks = 4;    // CShuffleBlockScene
constexpr uint32_t kBlockCount = 0, kOpened = 4, kBlocks = 0xC, kContents = 0x1C;    // CShuffleBlockSystem; a block is its content and its size

void ShuffleBlocks(CpuContext* ctx, uint32_t scene, const netplay::Hash& drawn) {
    const uint32_t system = Memory::Read32(scene + kSceneSystem);
    const uint32_t count = std::min(Memory::Read32(system + kBlockCount), 6u), opened = Memory::Read32(system + kOpened);
    if (opened != 1) return;
    const uint32_t won = system + kContents;
    std::vector<uint8_t> contents(count), sizes(count);
    uint32_t chosen = count;
    for (uint32_t i = 0; i < count; ++i) {
        contents[i] = Memory::Read8(system + kBlocks + i * 2);
        sizes[i] = Memory::Read8(system + kBlocks + i * 2 + 1);
        if (contents[i] != 0xFF) continue;
        chosen = i;
        contents[i] = static_cast<uint8_t>(Memory::Read32(won));
    }
    if (chosen == count) return;
    Trace("blocks before", contents);
    std::size_t word = 0;
    for (const uint8_t size : {uint8_t{0}, uint8_t{1}}) {
        std::vector<uint32_t> blocks;    // of this size, with the chosen one in front
        for (uint32_t i = 0; i < count; ++i)
            if (sizes[i] == size) blocks.insert(i == chosen ? blocks.begin() : blocks.end(), i);
        std::vector<uint8_t> left;
        for (const uint32_t i : blocks) left.push_back(contents[i]);
        // In an order that doesn't depend on the choice. So which block of a size they choose changes nothing, not even for
        // a player who gets the turn played again and knows the draw by then.
        std::sort(left.begin(), left.end());
        for (const uint32_t i : blocks) {
            const std::size_t pick = Word(drawn, word++) % left.size();
            contents[i] = left[pick];
            left.erase(left.begin() + static_cast<std::ptrdiff_t>(pick));
        }
    }
    Trace("blocks after", contents);
    Trace("block chosen", std::array{chosen});
    Memory::Write32(won, contents[chosen]);
    const FsGuest::Stack stack(ctx);
    for (uint32_t i = 0; i < count; ++i) {
        if (i != chosen) Memory::Write8(system + kBlocks + i * 2, contents[i]);
        FsGuest::Call(ctx, 0x800F086Cu, {Memory::Read32(scene + kSceneBlocks + i * 4), contents[i]});    // CHatenaBlock::SetCard
    }
}

// ---- Slurpodrome

constexpr uint32_t kR2 = 0x80820DA0;
constexpr uint32_t kGenerator = 0x80815690;    // the four words that Game::MG draws from
constexpr uint32_t kLanes = 5, kColumns = 5, kCells = kLanes * kColumns;
// Game::Race::System
constexpr uint32_t kGame = 0x28, kCourse = 0x26C, kLaneSize = 0x18, kSlimes = 0x2F4, kChests = 0x308, kMoles = 0x36C, kShadows = 0x44C,
                   kShadowCount = 64, kPicked = 0x5A4, kSeed = 0x5D5;
constexpr uint32_t kPosition = 0x3C;                         // of anything on the course
constexpr uint32_t kChestContent = 0xD4, kChestSize = 0xE4;    // Game::Race::Treasure
constexpr uint32_t kMoleSize = 0xD8, kShadowSize = 0xD8, kShadowOf = 0xCC;    // Topo and Shadow
constexpr uint32_t kMoleContent = 3, kMimicContent = 4;

bool g_contentsNext = false;
std::array<uint32_t, 4> g_contentsFrom{};

using Position = std::array<uint32_t, 3>;
Position PositionOf(uint32_t object) { return {Memory::Read32(object + kPosition), Memory::Read32(object + kPosition + 4), Memory::Read32(object + kPosition + 8)}; }
void Put(uint32_t object, const Position& at) {
    for (uint32_t i = 0; i < 3; ++i) Memory::Write32(object + kPosition + i * 4, at[i]);
}
using Course = std::array<uint32_t, kCells>;
Course ReadCourse(uint32_t system) {
    Course course{};
    for (uint32_t i = 0; i < kCells; ++i) course[i] = Memory::Read32(system + kCourse + 4 + i / kColumns * kLaneSize + i % kColumns * 4);
    return course;
}

// The cells that have what others lack, and the other way around.
struct Difference { std::vector<uint32_t> no_longer, now; };
Difference Compare(const Course& before, const Course& after, uint32_t content) {
    Difference difference;
    for (uint32_t i = 0; i < kCells; ++i) {
        if (before[i] == content && after[i] != content) difference.no_longer.push_back(i);
        if (before[i] != content && after[i] == content) difference.now.push_back(i);
    }
    return difference;
}

uint32_t NewObject(CpuContext* ctx, uint32_t size) { return FsGuest::Call(ctx, 0x80009ACCu, {size}); }    // Task::Heap's operator new
void Kill(CpuContext* ctx, uint32_t object) { FsGuest::Call(ctx, 0x80009980u, {object}); }

// A chest that bites is another model.
void PlaceChests(CpuContext* ctx, uint32_t system, const Course& before, const Course& after) {
    const auto slot = [&](uint32_t cell) { return system + kChests + cell * 4; };
    Difference mimics = Compare(before, after, kMimicContent);
    while (!mimics.no_longer.empty() && !mimics.now.empty()) {
        const uint32_t a = slot(mimics.no_longer.back()), b = slot(mimics.now.back());
        mimics.no_longer.pop_back();
        mimics.now.pop_back();
        const uint32_t one = Memory::Read32(a), other = Memory::Read32(b);
        const Position at = PositionOf(one);
        Put(one, PositionOf(other));
        Put(other, at);
        Memory::Write32(a, other);
        Memory::Write32(b, one);
    }
    mimics.now.insert(mimics.now.end(), mimics.no_longer.begin(), mimics.no_longer.end());
    for (const uint32_t cell : mimics.now) {
        const uint32_t old = Memory::Read32(slot(cell)), chest = NewObject(ctx, kChestSize);
        if (chest == 0) continue;
        FsGuest::Call(ctx, 0x801574E0u, {chest, system, Memory::Read32(system + kGame), after[cell]});    // Treasure::Treasure
        Put(chest, PositionOf(old));
        Memory::Write32(slot(cell), chest);
        Kill(ctx, old);
    }
    for (uint32_t i = 0; i < kCells; ++i)
        if (after[i] != 0) Memory::Write32(Memory::Read32(slot(i)) + kChestContent, after[i]);
}

// Moles hide under chests.
void PlaceMoles(CpuContext* ctx, uint32_t system, const Course& before, const Course& after) {
    const auto slot = [&](uint32_t cell) { return system + kMoles + cell * 4; };
    const auto shadow = [&](uint32_t of) {    // where the one of this slot is, or a free place for 0
        for (uint32_t i = 0; i < kShadowCount; ++i) {
            const uint32_t at = system + kShadows + i * 4, object = Memory::Read32(at);
            if (of == 0 ? object == 0 : object != 0 && Memory::Read32(object + kShadowOf) == of) return at;
        }
        return 0u;
    };
    Difference moles = Compare(before, after, kMoleContent);
    for (const uint32_t cell : moles.now) {
        const Position at = PositionOf(Memory::Read32(system + kChests + cell * 4));
        uint32_t mole = 0;
        if (!moles.no_longer.empty()) {
            const uint32_t from = slot(moles.no_longer.back());
            moles.no_longer.pop_back();
            mole = Memory::Read32(from);
            Memory::Write32(from, 0);
            if (const uint32_t its = shadow(from); its != 0) Memory::Write32(Memory::Read32(its) + kShadowOf, slot(cell));
        } else if (mole = NewObject(ctx, kMoleSize); mole != 0) {
            FsGuest::Call(ctx, 0x80157A68u, {mole, system, Memory::Read32(system + kGame)});    // Topo::Topo
            const uint32_t place = shadow(0), its = place != 0 ? NewObject(ctx, kShadowSize) : 0;
            if (its != 0) {
                ctx->fpr[1].d = ReadFloat(kR2 - 0x5B5C);
                FsGuest::Call(ctx, 0x801580F0u, {its, system, Memory::Read32(system + kGame), slot(cell), 0x804237D3u});    // Shadow::Shadow
                Memory::Write32(place, its);
            }
        }
        if (mole != 0) Put(mole, at);
        Memory::Write32(slot(cell), mole);
    }
    for (const uint32_t cell : moles.no_longer) {
        const uint32_t from = slot(cell);
        if (const uint32_t its = shadow(from); its != 0) {
            Kill(ctx, Memory::Read32(its));
            Memory::Write32(its, 0);
        }
        Kill(ctx, Memory::Read32(from));
        Memory::Write32(from, 0);
    }
}

// How fast a slime is along the way, drawn as its constructor does it. Doubles, so that no compiler rounds it differently.
void DrawSpeeds(CpuContext* ctx, uint32_t slime) {
    constexpr uint32_t kSteps = 25, kNow = 0xF0, kSpeeds = 0xF8, kAverage = 0x15C;
    const auto constant = [](uint32_t offset) { return static_cast<double>(ReadFloat(kR2 - offset)); };
    const auto random = [&](uint32_t below) { return static_cast<int>(FsGuest::Call(ctx, 0x80151434u, {below})); };
    const auto rounded = [](double value) { return static_cast<double>(static_cast<float>(value)); };
    const double least = constant(0x59E8), range = constant(0x59E4), hundred = constant(0x59C8);
    const double average = rounded(least + rounded(rounded(range * random(11)) / constant(0x59E0)));
    std::array<double, kSteps> speeds{};
    double sum = 0;
    for (uint32_t i = 0; i < kSteps; ++i) {
        const double spread = rounded(constant(0x59DC) + rounded(rounded(constant(0x59D8) * i) / constant(0x59D4)));
        if (i == 0 || i == 23 || random(3) == 0) {
            const double from = rounded(constant(0x59D0) - rounded(spread * constant(0x59CC)));
            speeds[i] = rounded(from + rounded(rounded(spread * random(101)) / hundred));
        } else {
            speeds[i] = speeds[i - 1];
        }
        sum = rounded(sum + speeds[i]);
    }
    const double scale = rounded(rounded(constant(0x59C4) * average) / sum);
    for (uint32_t i = 0; i < kSteps; ++i) {
        speeds[i] = rounded(speeds[i] * scale);
        WriteFloat(slime + kSpeeds + i * 4, static_cast<float>(speeds[i]));
    }
    WriteFloat(slime + kAverage, static_cast<float>(average));
    WriteFloat(slime + kNow, static_cast<float>(speeds[0] * rounded(least + rounded(rounded(range * random(100)) / hundred))));
}

void LayOutCourse(CpuContext* ctx, uint32_t system, const netplay::Hash& drawn) {
    const FsGuest::Stack stack(ctx);
    std::array<uint32_t, 4> generator{};
    for (uint32_t i = 0; i < 4; ++i) generator[i] = Memory::Read32(kGenerator + i * 4);
    const Course before = ReadCourse(system);
    // The game draws how many chests each lane has and where they stand, which everybody can see, before it draws what is in
    // them. So it draws all of it again, the same way up to there: see FS_ArcadeRaceDraws.
    uint32_t seed = 0;
    for (uint32_t i = 0; i < 4; ++i) seed |= static_cast<uint32_t>(Memory::Read8(system + kSeed + i)) << i * 8;
    for (std::size_t i = 0; i < g_contentsFrom.size(); ++i) g_contentsFrom[i] = Word(drawn, i) | 1u;
    FsGuest::Call(ctx, 0x801514D8u, {seed});    // MG::SetSeed
    g_contentsNext = true;
    FsGuest::Call(ctx, 0x80155CCCu, {system + kCourse});    // Core::GenerateSetting
    g_contentsNext = false;
    const Course after = ReadCourse(system);
    for (uint32_t i = 0; i < kCells; ++i)
        if ((before[i] == 0) != (after[i] == 0)) RT_LOG(RT_TAG_RUNTIME) << "Online: a chest of the Slurpodrome moved" << std::endl;
    Trace("course before", before);
    Trace("course after", after);
    PlaceChests(ctx, system, before, after);
    PlaceMoles(ctx, system, before, after);
    for (uint32_t i = 0; i < kLanes; ++i) DrawSpeeds(ctx, Memory::Read32(system + kSlimes + i * 4));
    for (uint32_t i = 0; i < 4; ++i) Memory::Write32(kGenerator + i * 4, generator[i]);
}
} // namespace

void Begin() { g_decided = g_contentsNext = false; }
} // namespace Choice
} // namespace OnlineArcade

// CShuffleBlockScene::UpdateOpen: a block is chosen, and opens.
extern "C" void FS_ArcadeBlockOpens(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x800F4308u);
    const uint32_t scene = ctx->gpr[3];
    if (!OnlineArcade::Choice::Decide([&](const netplay::Hash& drawn) { OnlineArcade::Choice::ShuffleBlocks(ctx, scene, drawn); })) return;
    ctx->gpr[3] = scene;
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00F4308, FS_ArcadeBlockOpens, "FS_ArcadeBlockOpens");

// Game::Race::System::proc_startWait: the players choose their slimes, and then the race starts.
extern "C" void FS_ArcadeRaceStarts(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80152668u);
    const uint32_t system = ctx->gpr[3];
    if (Memory::Read32(system + OnlineArcade::Choice::kPicked) >= 4) {
        if (!OnlineArcade::Choice::Decide([&](const netplay::Hash& drawn) { OnlineArcade::Choice::LayOutCourse(ctx, system, drawn); })) return;
        ctx->gpr[3] = system;
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0152668, FS_ArcadeRaceStarts, "FS_ArcadeRaceStarts");

// Game::MG::GetRandom(below). The first time that a course is drawn with 100 is for what is in the first chest.
extern "C" void FS_ArcadeRaceDraws(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80151434u);
    namespace Choice = OnlineArcade::Choice;
    if (Choice::g_contentsNext && ctx->gpr[3] == 100) {
        Choice::g_contentsNext = false;
        for (uint32_t i = 0; i < 4; ++i) Memory::Write32(Choice::kGenerator + i * 4, Choice::g_contentsFrom[i]);
    }
    (*next)(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0151434, FS_ArcadeRaceDraws, "FS_ArcadeRaceDraws");
