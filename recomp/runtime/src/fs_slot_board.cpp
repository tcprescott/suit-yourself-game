#include "fs_slot_board.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <utility>

#include <aurora/aurora.h>
#include <aurora/texture.hpp>
#include <dolphin/gx.h>
#include <xxhash.h>

#include "memory.h"

namespace FsSlotBoard {
namespace {
// The game's boards, by the XXH64 of their contents: one for each language, with mushrooms and pipes or slimes and wings.
constexpr std::array<uint64_t, 14> kStandard{
    0x0f3a38c736042470ull, 0x1a0111c353f49c1dull, 0x30c4e6599cd02507ull, 0x409aa2bcd08c7004ull, 0x5079e62bfd6aa576ull,
    0x53a9db3fb8d3cf79ull, 0x5c927a660d511aaeull, 0x65a382bcb85e6083ull, 0x688a29df641b5082ull, 0x781466c3a3c5c656ull,
    0xaa23e05843781f76ull, 0xc01b994c4e6bf11dull, 0xc7882306b36cf1d6ull, 0xf4bfb387ca63afedull};
constexpr std::array<uint64_t, 14> kEasy{
    0x08726b765feffac4ull, 0x0bca975a2375f87aull, 0x169c04d6434de992ull, 0x506b8984c27f7c63ull, 0x5ffe0517bf7d7e06ull,
    0x8cc0dd2223270a3aull, 0x9167a64662116fe3ull, 0x91c547bcac1a353full, 0x947574692fb8b138ull, 0xa2715eac84878736ull,
    0xab3f061edd345abfull, 0xcfb0dffa3444b7a5ull, 0xefa8ddae19c458e6ull, 0xf0ea02c9016de78dull};
constexpr int kScale = 4;    // The board fills about a third of the picture.

std::mutex g_lock;
std::optional<Rows> g_rows;     // what to show, until the board has been seen
uint32_t g_board = 0;           // where the board was the last time that the game set it up
struct Replaced {
    std::vector<uint8_t> shown;    // Aurora reads it for as long as it is registered
    aurora::texture::ReplacementRegistration registration;
};
std::optional<Replaced> g_replaced;

void TakeAway() {
    if (g_replaced) aurora::texture::unregister_replacement(g_replaced->registration);
    g_replaced.reset();
}
} // namespace

Kind KindOf(uint64_t hash) {
    return std::ranges::find(kStandard, hash) != kStandard.end() ? Kind::Standard : std::ranges::find(kEasy, hash) != kEasy.end() ? Kind::Easy : Kind::None;
}

namespace {
// Draws the board that is at this address, if one is and there is something to show.
void DrawBoard(uint32_t address) {
    if (!g_rows || address == 0) return;
    constexpr size_t kBytes = kWidth * kHeight / 2;
    const uint8_t* data = Memory::GetPointer(address, kBytes);
    if (data == nullptr) return;
    const uint64_t hash = XXH64(data, kBytes, 0);
    const Kind kind = KindOf(hash);
    if (kind == Kind::None) return;
    std::vector<uint8_t> shown = Draw(data, kind, *g_rows, kScale);
    // Ahead of texture packs, which are registered with a lower priority.
    auto registration = aurora::texture::register_replacement(
        aurora::texture::TextureSourceKey{.textureHash = hash, .width = kWidth, .height = kHeight, .format = GX_TF_CMPR},
        {.bytes = shown, .width = kWidth * kScale, .height = kHeight * kScale, .gxFormat = GX_TF_RGBA8_PC, .label = "slot board"});
    g_replaced.emplace(Replaced{std::move(shown), std::move(registration)});
    g_rows.reset();    // The board stays the same for the whole game.
}
} // namespace

void Show(const Rows& rows) {
    const std::lock_guard lock(g_lock);
    TakeAway();
    g_rows = rows;
    DrawBoard(g_board);    // The game sets the board up only once, often before the prizes are known.
}

void ShowGames() {
    const std::lock_guard lock(g_lock);
    TakeAway();
    g_rows.reset();
}

void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format) {
    if (width != kWidth || height != kHeight || format != GX_TF_CMPR) return;
    const std::lock_guard lock(g_lock);
    g_board = address;
    DrawBoard(address);
}

} // namespace FsSlotBoard
