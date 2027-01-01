// Pictures of Mii heads for the Mii maker. The game contains Nintendo's Mii library and the disc its shapes, so
// the game draws them: once a frame a few heads go to a corner of its frame buffer, before its own picture,
// just as it makes the faces for "Choose a Mii". Aurora then hands the pixels back a few frames later.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include <aurora/imgui.h>
#include <dolphin/gx.h>

#include "abi_bridge.h"
#include "fs_mii_face.h"
#include "gx_worker.h"
#include "hle_stubs.h"
#include "memory.h"

void EnsureAuroraFrameActive();    // from gx_internal.h

namespace FsMiiFace {
namespace {
using Bytes = std::array<std::uint8_t, mii::kMiiSize>;

constexpr uint32_t kMiiManager = 0x80818D30u;   // its copy of the Mii database is at +0x10
constexpr std::size_t kBatch = 3;               // heads per frame
constexpr std::uint64_t kPatience = 60;         // frames until a picture that never came is asked for again

struct Look {
    Bytes mii{};
    float turn = 0.0f;
    int size = 0;
    bool operator==(const Look&) const = default;
};
struct Place {
    Look wanted, shown;
    ImTextureID texture = 0;
    int textureSize = 0;
    bool waiting = false;       // in a batch
    std::uint64_t asked = 0;    // the last frame in which it was on the screen
};
struct Batch {
    AuroraReadbackStream stream = 0;
    std::vector<std::pair<int, Look>> heads;    // the place of each, and what was drawn
    std::uint64_t first = 0;                    // the key of the first head
    std::uint64_t since = 0;
    uint32_t memory = 0;                        // of the game, until its picture is finished
    std::array<std::uint32_t, kBatch> copies{}; // only their addresses are used, to tell the copies apart
};

std::map<int, Place> g_places;
std::array<Batch, 3> g_batches;
std::uint64_t g_frame = 0, g_nextKey = 1;
CpuContext* g_cpu = nullptr;

// Calls a function of the game, or what the runtime has in its place.
uint32_t Call(uint32_t address, std::initializer_list<uint32_t> whole, std::initializer_list<float> real = {}) {
    const uint32_t lr = g_cpu->lr, sp = g_cpu->gpr[1];
    std::size_t i = 3;
    for (const uint32_t argument : whole) g_cpu->gpr[i++] = argument;
    i = 1;
    for (const float argument : real) g_cpu->fpr[i++].d = argument;
    InvokeIndirectCpu(address, g_cpu);
    g_cpu->gpr[1] = sp;
    g_cpu->lr = lr;
    return g_cpu->gpr[3];
}

void WriteFloats(uint32_t address, std::initializer_list<float> values) {
    for (const float value : values) {
        Memory::WriteFloat32(address, value);
        address += 4;
    }
}

// Draws one head in the top left corner of the frame buffer. `room` is at least kRoom bytes, `work` what
// RFLGetModelBufferSize() asks for.
constexpr uint32_t kRoom = 0x200;
bool DrawHead(const Look& look, uint32_t room, uint32_t work, uint32_t resolution) {
    const uint32_t model = room, matrix = room + 0xA0, light = room + 0xE0, setting = room + 0x120;

    // The library only draws Miis from its databases, so this one takes the first slot for a moment.
    const uint32_t slot = Memory::Read32(Memory::Read32(kMiiManager) + 0x10u) + 4u;
    Bytes before;
    for (uint32_t i = 0; i < before.size(); ++i) {
        before[i] = Memory::Read8(slot + i);
        Memory::Write8(slot + i, look.mii[i]);
    }
    const uint32_t failed = Call(0x803A7DB0u, {model, 0, 0, 0, work, resolution, 1});   // RFLInitCharModel
    for (uint32_t i = 0; i < before.size(); ++i) Memory::Write8(slot + i, before[i]);
    if (failed != 0) return false;

    const auto size = static_cast<float>(look.size);
    Call(0x802B1750u, {}, {0.0f, 0.0f, size, size, 0.0f, 1.0f});                        // GXSetViewport
    Call(0x802B17D0u, {0, 0, static_cast<uint32_t>(look.size), static_cast<uint32_t>(look.size)}); // GXSetScissor

    // A camera far away with a narrow view, so that the head is not distorted.
    constexpr float kDistance = 600.0f, kMiddle = 34.0f, kHalf = 52.0f, kNear = 400.0f, kFar = 800.0f;
    WriteFloats(matrix, {kDistance / kHalf, 0, 0, 0, 0, kDistance / kHalf, 0, 0, 0, 0, -kNear / (kFar - kNear),
                         -kFar * kNear / (kFar - kNear), 0, 0, -1, 0});
    Call(0x802B1380u, {matrix, 0});                                                     // GXSetProjection
    const float c = std::cos(look.turn), s = std::sin(look.turn);
    WriteFloats(matrix, {c, 0, s, 0, 0, 1, 0, -kMiddle, -s, 0, c, -kDistance});
    Call(0x803A8190u, {model, matrix});                                                 // RFLSetMtx
    Call(0x802B15A0u, {0});                                                             // GXSetCurrentMtx

    // One white light from above the camera, the same from any distance. See GXLightObj in gx_lighting.cpp.
    for (uint32_t i = 0; i < 0x40; i += 4) Memory::Write32(light + i, 0);
    Memory::Write32(light + 0x0Cu, 0x8C8C8CFFu);
    WriteFloats(light + 0x10u, {1, 0, 0, 1, 0, 0, -30000, 60000, 60000});
    Call(0x802AE7E0u, {light, 1});                                                      // GXLoadLightObjImm
    Memory::Write8(setting, 1);
    Memory::Write32(setting + 0x04u, 1);                                                // light 0
    Memory::Write32(setting + 0x08u, 2);                                                // clamped
    Memory::Write32(setting + 0x0Cu, 2);                                                // no attenuation
    Memory::Write32(setting + 0x10u, 0xA0A0A0FFu);                                      // the light everywhere
    Memory::Write8(setting + 0x14u, 1);
    Call(0x803A8250u, {setting});                                                       // RFLLoadDrawSetting
    Call(0x803A8550u, {model});                                                         // RFLDrawOpa
    Call(0x803A8560u, {model});                                                         // RFLDrawXlu
    return true;
}

// Copies the corner out of the frame buffer, or only clears it.
void CopyCorner(int size, const void* to) {
    GxWorker::Run([size, to] {
        const auto side = static_cast<u16>(size);
        GXSetTexCopySrc(0, 0, side, side);
        GXSetTexCopyDst(side, side, GX_TF_RGBA8, GX_FALSE);
        GXCopyTex(const_cast<void*>(to), GX_TRUE);
    });
}

void FreeMemory(Batch& batch) {
    if (batch.memory != 0) Call(0x8000D478u, {batch.memory});                           // Memory::free
    batch.memory = 0;
}

void DrawBatch(Batch& batch, const std::vector<int>& places) {
    int largest = 0;
    for (const int place : places) largest = std::max(largest, g_places[place].wanted.size);
    const uint32_t resolution = largest > 256 ? 256 : 128;
    const uint32_t needed = Call(0x803A7CD0u, {resolution, 1});                         // RFLGetModelBufferSize
    // A place for each head: Aurora may still read the first one while the next is being made.
    const uint32_t step = (kRoom + needed + 31u) & ~31u;
    batch.memory = Call(0x8000D474u, {step * static_cast<uint32_t>(places.size())});    // Memory::memalign32
    if (batch.memory == 0) return;
    const uint32_t room = batch.memory;

    batch.first = g_nextKey;
    batch.since = g_frame;
    batch.heads.clear();
    Call(0x80019F44u, {1});                                                             // System::SetPixelFmt
    const uint32_t scissor = room + 0x1C0u;
    Call(0x802B1840u, {scissor, scissor + 4, scissor + 8, scissor + 12});               // GXGetScissor
    Memory::Write32(room + 0x1E0u, 0);
    Call(0x802ADE20u, {room + 0x1E0u, 0x00FFFFFFu});                                    // GXSetCopyClear
    Call(0x802ADEA0u, {0, 0, 0, 0});                                                    // GXSetCopyFilter
    static std::uint32_t nowhere;
    CopyCorner(largest, &nowhere);

    std::vector<AuroraReadbackCopySrc> copies;
    for (std::size_t i = 0; i < places.size(); ++i) {
        const int number = places[i];
        const uint32_t own = room + step * static_cast<uint32_t>(i);
        Place& place = g_places[number];
        const Look look = place.wanted;
        if (DrawHead(look, own, own + kRoom, resolution)) {
            const void* const to = &batch.copies[copies.size()];
            CopyCorner(look.size, to);
            copies.push_back({g_nextKey++, to});
            batch.heads.emplace_back(number, look);
            place.waiting = true;
        } else {
            place.shown = look;     // a Mii that games refuse; keep the picture before it
        }
    }
    if (!copies.empty())
        GxWorker::Run([stream = batch.stream, copies] {
            AuroraReadbackCaptureCopies(stream, copies.data(), static_cast<u32>(copies.size()));
        });
    Call(0x802B17D0u, {Memory::Read32(scissor), Memory::Read32(scissor + 4), Memory::Read32(scissor + 8),
                       Memory::Read32(scissor + 12)});                                  // GXSetScissor
    Call(0x80356AD0u, {0x7FFu});                                // G3DState::Invalidate: set everything afresh
    if (copies.empty()) FreeMemory(batch);
}

// GX_TF_RGBA8 holds blocks of 4 by 4 pixels: first all their alpha and red, then all their green and blue.
std::vector<std::uint8_t> Untile(const std::vector<std::uint8_t>& data, int size) {
    std::vector<std::uint8_t> pixels(data.size());
    const std::uint8_t* block = data.data();
    for (int top = 0; top < size; top += 4) {
        for (int left = 0; left < size; left += 4, block += 64) {
            for (int i = 0; i < 16; ++i) {
                std::uint8_t* const pixel = &pixels[static_cast<std::size_t>((top + i / 4) * size + left + i % 4) * 4];
                pixel[0] = block[2 * i + 1];
                pixel[1] = block[32 + 2 * i];
                pixel[2] = block[32 + 2 * i + 1];
                pixel[3] = block[2 * i];
            }
        }
    }
    return pixels;
}

void Collect(Batch& batch) {
    std::vector<std::vector<std::uint8_t>> data;
    std::vector<AuroraReadbackDest> results;
    for (std::size_t i = 0; i < batch.heads.size(); ++i) {
        const int size = batch.heads[i].second.size;
        data.emplace_back(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4);
        results.push_back({batch.first + i, data.back().data(), static_cast<u32>(data.back().size()), GX_FALSE});
    }
    const bool arrived = AuroraReadbackGet(batch.stream, results.data(), static_cast<u32>(results.size()));
    if (!arrived && g_frame - batch.since < kPatience) return;
    for (std::size_t i = 0; i < batch.heads.size(); ++i) {
        const auto& [number, look] = batch.heads[i];
        Place& place = g_places[number];
        place.waiting = false;
        if (!results[i].found) continue;
        const auto side = static_cast<uint32_t>(look.size);
        const auto pixels = Untile(data[i], look.size);
        if (place.texture != 0 && place.textureSize == look.size) {
            aurora_imgui_update_texture(place.texture, side, side, pixels.data());
        } else {
            place.texture = aurora_imgui_add_texture(side, side, pixels.data());
            place.textureSize = look.size;
        }
        place.shown = look;
    }
    batch.heads.clear();
    FreeMemory(batch);
}

template <std::size_t Count>
void ReadTable(std::array<ImU32, Count>& colors, uint32_t address) {
    for (ImU32& color : colors) {
        color = IM_COL32(Memory::Read8(address), Memory::Read8(address + 1), Memory::Read8(address + 2), 255);
        address += 4;
    }
}
} // namespace

ImTextureID Get(int number, const mii::Mii& mii, float turn, int size) {
    Place& place = g_places[number];
    // The library refuses a Mii without a name or an ID, which a new one does not have yet.
    mii::Mii head = mii;
    head.name = u"Mii";
    head.id = {0x80, 0, 0, 0, 0, 0, 0, 1};
    place.wanted = {mii::encode(head), turn, size};
    place.asked = g_frame;
    return place.texture;
}

Colors ReadColors() {
    Colors colors;
    ReadTable(colors.skin, 0x8044D318u);
    ReadTable(colors.hair, 0x8044D330u);
    ReadTable(colors.glasses, 0x8044D370u);
    ReadTable(colors.favorite, 0x8044D388u);
    ReadTable(colors.eyes, 0x8044D430u);
    ReadTable(colors.mouth, 0x8044D468u);
    return colors;
}

void EveryFrame(CpuContext* ctx) {
    ++g_frame;
    g_cpu = ctx;
    for (Batch& batch : g_batches)
        if (!batch.heads.empty()) Collect(batch);

    std::vector<int> places;
    for (const auto& [number, place] : g_places) {
        // Only what was on the screen just now.
        if (place.asked == 0 || place.asked + 2 < g_frame || place.waiting || place.wanted == place.shown) continue;
        places.push_back(number);
        if (places.size() == kBatch) break;
    }
    if (places.empty()) return;
    const auto batch = std::find_if(g_batches.begin(), g_batches.end(), [](const Batch& b) { return b.heads.empty(); });
    if (batch == g_batches.end()) return;
    const uint32_t manager = Memory::Read32(kMiiManager);
    if (manager == 0 || Memory::Read32(manager + 0x10u) == 0 || Call(0x803A3B30u, {}) == 0) return; // RFLAvailable
    if (batch->stream == 0) batch->stream = AuroraReadbackCreateStream();
    EnsureAuroraFrameActive();
    DrawBatch(*batch, places);
}

void WhileHeld() {
    if (g_cpu == nullptr) return;
    // The game is in the middle of a call here, and must find its registers as they were.
    const CpuContext before = *g_cpu;
    EveryFrame(g_cpu);
    *g_cpu = before;
}
} // namespace FsMiiFace
