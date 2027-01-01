// Drawing lists from a stranger's model file against WiiCompiled's and Aurora's real code. Run it with guest_lists.sh.
// The first part is the frame of WiiCompiled's own gx_pure_native_tests.cpp.
#define MKW_TRANSLATED_GUEST_REGION 0

#include "gx_test_common.hpp"
#include "hle/gx/gx_internal.h"
#include "guest_abi/dispatch.h"
#include "guest_wait.h"

#undef PPC_NATIVE_OVERRIDE
#undef PPC_NATIVE_OVERRIDE_VOID
#define PPC_NATIVE_OVERRIDE(...)
#define PPC_NATIVE_OVERRIDE_VOID(...)
#include "hle/gx/gx_worker.cpp"
#include "hle/gx/gx_frame.cpp"
#include "hle/gx/gx_utils.cpp"
#include "hle/gx/gx_objects.cpp"
#include "hle/gx/gx_texture.cpp"
#include "hle/gx/gx_indirect.cpp"
#include "hle/gx/gx_lighting.cpp"
#include "hle/gx/gx_pixel.cpp"
#include "hle/gx/gx_tev.cpp"
#include "hle/gx/gx_transform.cpp"
#include "hle/gx/gx_vertex.cpp"
#include "hle/gx/gx_dl.cpp"
#include "hle/gx/gx_fifo.cpp"
#include "gx_texture_binding_support/guest_memory.h"

#include <bit>
#include <random>
#include <utility>

// Everything outside the GX natives, the worker and the frame begin.
std::atomic_bool g_auroraFrameActive{false};
std::atomic_bool g_auroraFrameHadWork{false};
float MemoryInline::ReadFloat32Slow(uint32_t address) { return std::bit_cast<float>(Read32Slow(address)); }
void TranslatedFunctionRegistry::Register(TranslatedFunctionInfo) {}
bool GameHold::HoldExit() { return {}; }
uint32_t ModelOfMatrices(uint32_t) { return 0; }
uint32_t aurora_get_frame_interpolation_fps() { return 0; }
void InvalidateEfbCopyDestinationsForRange(uint32_t, uint32_t) {}
void AssertMkwOffscreenScreenBypass() {}
void UpdateMkwDynamicAspectSurface(uint32_t, uint32_t) {}
void VI_HLE_PollRetrace(CpuContext*) {}
void Audio_HLE_PollDeferred() {}
extern "C" void OS_HLE_ProcessAlarmsDeferred(int) {}
bool Fiber::GuestFiberManager::IsInitialized() { return false; }
void NandCommit::WaitForPendingCommits() noexcept {}
void FriendCodeKeyboard::HandleEvents(const AuroraEvent*) noexcept {}
void SteamInputLayout::HandleEvents(const AuroraEvent*) {}
unsigned FsMenu::WindowGrowth() { return 0; }
namespace aurora::window { uint32_t picture_top() noexcept { return 0; } }
void SteamInputLayout::Release() noexcept {}
void settings_overlay::HandleEvents(const AuroraEvent*) noexcept {}
void settings_overlay::ReleaseControllers() noexcept {}
bool PerfStats::Enabled() noexcept { return false; }
void PerfStats::AddWait(WaitSite, std::chrono::steady_clock::duration) noexcept {}
void PerfStats::FlushTrace() noexcept {}
void PerfStats::OnGxWorkerFrame() noexcept {}

// Aurora's own waits: handling a resize, and releasing or recreating the surface at a frame begin,
// join its render worker and run the registered callback meanwhile.
static AuroraFrameWorkerWaitCallback g_auroraWait = nullptr;
static bool g_presentable = true;
static void JoinRenderWorker() {
    if (g_auroraWait != nullptr) {
        g_auroraWait();
    }
}
const AuroraEvent* aurora_update() {
    JoinRenderWorker();
    static const AuroraEvent none{};
    return &none;
}
AuroraDisplayMode aurora_get_display_mode() { return AURORA_DISPLAY_MODE_WINDOWED; }
bool aurora_begin_frame() { return true; }
bool aurora_begin_frame_window() {
    JoinRenderWorker();
    return g_presentable;
}
bool aurora_begin_frame_gx() { return true; }
void aurora_end_frame_gx(AuroraImguiFrame*) {}
void aurora_release_imgui_frame(AuroraImguiFrame*) {}

// Lists that come out of a model file (a community board's background) are data. They may draw nonsense, but must
// not reach Aurora's own commands, which carry addresses of this computer's memory.
void VI_HLE_ProcessRetracesDeferred(int) {}

namespace {
constexpr uint32_t kList = 0x80200000;

class GuestList : public GXFifoTest {
protected:
    void SetUp() override {
        GXFifoTest::SetUp();
        TextureBindingTest::memory.fill(0);
        g_hleGxState = HleGxState{};
        for (auto& array : g_hleGxState.vtxArray) array.base = 0x80100000;
        InvalidateAppliedAuroraState();
        g_auroraFrameActive = true;
    }
    void TearDown() override {
        g_auroraFrameActive = false;
        GXFifoTest::TearDown();
    }
    static void Cp(std::vector<uint8_t>& out, uint8_t reg, uint32_t value) {
        out.insert(out.end(), {0x08, reg, uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value)});
    }
    void Call(const std::vector<uint8_t>& list, bool decode = true) {
        std::memcpy(TextureBindingTest::Pointer(kList, list.size()), list.data(), list.size());
        CallDisplayList(kList, uint32_t(list.size()), true);
        if (decode) decode_fifo(flush_and_capture());
    }
    static constexpr uint32_t kDirectPos = 1u << 9, kMtxOnly = 1u;
    static constexpr uint32_t kXyzF32 = 1u | (4u << 1);

    // Two unfinished triangle corners of 12 bytes, whose bytes are an Aurora command if a corner is taken for 1 byte.
    static std::vector<uint8_t> HiddenCommand() {
        std::vector<uint8_t> v{0x90, 0, 2, 0, 0, GX_AURORA, uint8_t(GX_AURORA_MTX_SOURCE >> 8), uint8_t(GX_AURORA_MTX_SOURCE), 3,
                               0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
        v.resize(3 + 24);
        return v;
    }
};

// The list draws in the layout that was set before it, and changes the layout afterwards.
TEST_F(GuestList, LayoutChangedAfterADrawDoesNotTurnVerticesIntoCommands) {
    std::vector<uint8_t> before;
    Cp(before, 0x50, kDirectPos);
    Cp(before, 0x60, 0);
    Cp(before, 0x70, kXyzF32);
    auto list = HiddenCommand();
    Cp(list, 0x50, kMtxOnly);
    for (int round = 0; round < 3; ++round) {  // the later ones come from the scan cache
        Call(before);
        Call(list);
        EXPECT_NE(gxState().pnMtxSources[3].address, 0x1122334455667788u) << round;
        EXPECT_EQ(g_hleGxState.vtxDesc[GX_VA_PNMTXIDX], GX_DIRECT);
        EXPECT_EQ(g_hleGxState.vtxDesc[GX_VA_POS], GX_NONE);
        gxState().pnMtxSources = {};
    }
}

// Any mix of layouts, draws and layout changes: vertices filled with Aurora commands must stay vertices.
TEST_F(GuestList, RandomListsNeverReachAuroraCommands) {
    std::mt19937 random(std::getenv("FUZZ_SEED") ? std::atoi(std::getenv("FUZZ_SEED")) : 1);
    const auto pick = [&](uint32_t n) { return uint32_t(random() % n); };
    const uint8_t command[] = {GX_AURORA, uint8_t(GX_AURORA_MTX_SOURCE >> 8), uint8_t(GX_AURORA_MTX_SOURCE), 3,
                               0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    const auto rounds = std::getenv("FUZZ_ROUNDS") ? std::atoi(std::getenv("FUZZ_ROUNDS")) : 20000;
    int reached = 0;
    for (int round = 0; round < rounds; ++round) {
        std::vector<uint8_t> list;
        const uint32_t steps = 1 + pick(8);
        for (uint32_t step = 0; step < steps; ++step) {
            if (pick(2) == 0) {
                const uint8_t regs[] = {0x50, 0x60, uint8_t(0x70 + pick(2)), uint8_t(0x80 + pick(2)), uint8_t(0x90 + pick(2))};
                const uint8_t reg = regs[pick(5)];
                uint32_t value = random();
                if (pick(3) != 0) {  // mostly direct attributes, and types that exist
                    if (reg == 0x50) value &= 0xAA00 >> pick(2) << pick(2) | 0x1FF;
                    if (reg == 0x60) value &= 0x5555;
                    if ((reg & 0xF0) == 0x70) value &= ~(4u << 1 | 4u << 10 | 4u << 14 | 4u << 18 | 4u << 22);
                    if ((reg & 0xF0) == 0x80) value &= ~(4u << 1 | 4u << 10 | 4u << 19 | 4u << 28);
                    if ((reg & 0xF0) == 0x90) value &= ~(4u << 6 | 4u << 15 | 4u << 24);
                }
                Cp(list, reg, value);
            } else {
                const uint32_t count = pick(6);
                list.insert(list.end(), {uint8_t(0x90 | pick(2)), 0, uint8_t(count)});
                const uint32_t bytes = pick(4) == 0 ? pick(200) : count * CalcDLVertexSize(GXVtxFmt(list[list.size() - 3] & 7));
                const uint32_t shift = pick(12);
                for (uint32_t i = 0; i < bytes; ++i) list.push_back(i < shift ? 0 : command[(i - shift) % 12]);
            }
        }
        if (pick(4) == 0) {  // the same through a nested list
            constexpr uint32_t inner = kList + 0x10000;
            std::memcpy(TextureBindingTest::Pointer(inner, list.size()), list.data(), list.size());
            const uint32_t size = uint32_t(list.size());
            list = {0x40, 0x80, 0x21, 0, 0, uint8_t(size >> 24), uint8_t(size >> 16), uint8_t(size >> 8), uint8_t(size)};
        }
        Call(list, pick(4) == 0);
        // The game sets registers itself too, between lists.
        if (pick(4) == 0) {
            const uint8_t reg = uint8_t(0x70 + 0x10 * pick(3) + pick(2));
            GxCpDecode::ApplyCpRegWrite(reg, uint32_t(random()));
        }
        reached += gxState().pnMtxSources[3].address != 0;
        gxState().pnMtxSources = {};
    }
    EXPECT_EQ(reached, 0);
}
}  // namespace
