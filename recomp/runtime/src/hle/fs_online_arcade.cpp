// The random numbers of arcade games. What the games hide has to be the same on every computer in an online match, and
// again in a replay. So the functions that lay it out draw from random numbers of their own, made from one seed: the last
// draw that all players took part in, or the one in the match log.
// Whatever only moves pictures goes on with the game's usual ones, because no two computers draw those equally often.
#include "fs_online_arcade.h"

#include <array>

#include "abi_bridge.h"
#include "fs_mod_arcade.h"
#include "guest_function_imports.h"
#include "hle_stubs.h"
#include "memory.h"

namespace OnlineArcade {
namespace {
// Gm::Random, then Game::MG's generator with four words as well, then Math::Random, which has one.
constexpr std::array<uint32_t, 9> kWords{0x80814D68, 0x80814D6C, 0x80814D70, 0x80814D74, 0x80815690, 0x80815694, 0x80815698, 0x8081569C, 0x80817290};
std::array<uint32_t, kWords.size()> g_ours{};
constexpr uint32_t kSeedsByClock = 0x800EEB28;    // the constructor of CShuffleBlockSystem, with Math::Random
bool g_open = false, g_drawing = false;

void Swap() {
    for (std::size_t i = 0; i < kWords.size(); ++i) {
        const uint32_t word = Memory::Read32(kWords[i]);
        Memory::Write32(kWords[i], g_ours[i]);
        g_ours[i] = word;
    }
}

template <uint32_t kAddress>
void Draws(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(kAddress);
    const bool swap = g_open && !g_drawing;    // they call each other
    if (swap) Swap();
    g_drawing = g_drawing || swap;
    const uint32_t seed = Memory::Read32(kWords.back());
    (*next)(ctx);
    if (kAddress == kSeedsByClock && g_drawing) Memory::Write32(kWords.back(), seed);
    if (!swap) return;
    g_drawing = false;
    Swap();
}
} // namespace

void Begin(const netplay::Hash& seed) {
    for (std::size_t i = 0; i < g_ours.size(); ++i) {
        const std::size_t at = i * 3;
        g_ours[i] = static_cast<uint32_t>(seed[at]) << 24 | static_cast<uint32_t>(seed[at + 1]) << 16 | static_cast<uint32_t>(seed[at + 2]) << 8 | 1u;
    }
    g_open = true;
    Choice::Begin();
}
void End() { g_open = false; }

} // namespace OnlineArcade

// The translator looks for these lines in the text, so a macro can't write them.
extern "C" void FS_ArcadeSlotCube(CpuContext* ctx) { OnlineArcade::Draws<0x800EB7D0u>(ctx); }    // Game::Slot::Cube::Cube
REGISTER_NATIVE_WRAPPER_AS(0xF00EB7D0, FS_ArcadeSlotCube, "FS_ArcadeSlotCube");
extern "C" void FS_ArcadeSlotCubeStops(CpuContext* ctx) { OnlineArcade::Draws<0x800EBDECu>(ctx); }    // Game::Slot::Cube::Stop
REGISTER_NATIVE_WRAPPER_AS(0xF00EBDEC, FS_ArcadeSlotCubeStops, "FS_ArcadeSlotCubeStops");
extern "C" void FS_ArcadeSlots(CpuContext* ctx) {    // Game::Slot::System::System
    const uint32_t system = ctx->gpr[3];
    OnlineArcade::Draws<0x800ED6FCu>(ctx);
    FsMods::RoundTheBlocks::Ask(system);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00ED6FC, FS_ArcadeSlots, "FS_ArcadeSlots");
extern "C" void FS_ArcadeSlotResult(CpuContext* ctx) {    // Game::Slot::System::SetupCubeResult
    const uint32_t system = ctx->gpr[3];
    OnlineArcade::Draws<0x800EE040u>(ctx);
    FsMods::RoundTheBlocks::Change(system);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00EE040, FS_ArcadeSlotResult, "FS_ArcadeSlotResult");
extern "C" void FS_ArcadeBlocks(CpuContext* ctx) { OnlineArcade::Draws<0x800EEB28u>(ctx); }    // CShuffleBlockSystem::CShuffleBlockSystem
REGISTER_NATIVE_WRAPPER_AS(0xF00EEB28, FS_ArcadeBlocks, "FS_ArcadeBlocks");
extern "C" void FS_ArcadeBlockContents(CpuContext* ctx) {    // CShuffleBlockSystem::LotBlockData
    const uint32_t drawn = ctx->gpr[4];
    OnlineArcade::Draws<0x800EEBFCu>(ctx);
    FsMods::MemoryBlock::Change(drawn);
}
REGISTER_NATIVE_WRAPPER_AS(0xF00EEBFC, FS_ArcadeBlockContents, "FS_ArcadeBlockContents");
extern "C" void FS_ArcadeBlockScene(CpuContext* ctx) { OnlineArcade::Draws<0x800F2924u>(ctx); }    // CShuffleBlockScene::CShuffleBlockScene
REGISTER_NATIVE_WRAPPER_AS(0xF00F2924, FS_ArcadeBlockScene, "FS_ArcadeBlockScene");
extern "C" void FS_ArcadeBlockShuffle(CpuContext* ctx) { OnlineArcade::Draws<0x800F597Cu>(ctx); }    // CShuffleBlockScene::UpdateInfo, which draws once per swap
REGISTER_NATIVE_WRAPPER_AS(0xF00F597C, FS_ArcadeBlockShuffle, "FS_ArcadeBlockShuffle");
extern "C" void FS_ArcadeDarts(CpuContext* ctx) { OnlineArcade::Draws<0x8013D4BCu>(ctx); }    // Game::Darts::System::System
REGISTER_NATIVE_WRAPPER_AS(0xF013D4BC, FS_ArcadeDarts, "FS_ArcadeDarts");
extern "C" void FS_ArcadeDartsBoard(CpuContext* ctx) { OnlineArcade::Draws<0x8013FB68u>(ctx); }    // Game::Darts::Board::Create
REGISTER_NATIVE_WRAPPER_AS(0xF013FB68, FS_ArcadeDartsBoard, "FS_ArcadeDartsBoard");
extern "C" void FS_ArcadeRace(CpuContext* ctx) {    // Game::Race::System::System
    FsMods::Slurpodrome::Change();
    OnlineArcade::Draws<0x80151540u>(ctx);
}
REGISTER_NATIVE_WRAPPER_AS(0xF0151540, FS_ArcadeRace, "FS_ArcadeRace");
extern "C" void FS_ArcadeRaceCourse(CpuContext* ctx) { OnlineArcade::Draws<0x80151AA8u>(ctx); }    // Game::Race::System::Create
REGISTER_NATIVE_WRAPPER_AS(0xF0151AA8, FS_ArcadeRaceCourse, "FS_ArcadeRaceCourse");
extern "C" void FS_ArcadeRacer(CpuContext* ctx) { OnlineArcade::Draws<0x80156448u>(ctx); }    // Game::Race::Slime::Slime
REGISTER_NATIVE_WRAPPER_AS(0xF0156448, FS_ArcadeRacer, "FS_ArcadeRacer");
