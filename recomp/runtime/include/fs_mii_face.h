#pragma once

#include <imgui.h>

#include "mii/mii.h"

#include <array>

struct CpuContext;

// Pictures of Mii heads for the Mii maker, drawn by the game itself.
namespace FsMiiFace {
constexpr int kLargest = 448;   // the console's picture is 456 lines high

// The picture to show at `place`, or 0 if there is none yet. When the Mii, `turn` (in radians) or `size` (in
// pixels, a multiple of 4) differ from what is there, the old picture stays until the new one is drawn.
ImTextureID Get(int place, const mii::Mii& mii, float turn, int size);

// The game's own colors, in the order of a Mii's numbers. Only once the game has started.
struct Colors {
    std::array<ImU32, 6> skin{}, eyes{}, glasses{};
    std::array<ImU32, 8> hair{};
    std::array<ImU32, 3> mouth{};
    std::array<ImU32, 12> favorite{};
};
Colors ReadColors();

void EveryFrame(CpuContext* ctx);   // on the game's thread, before it draws its own picture
void WhileHeld();                   // instead of that, while GameHold::Hold() keeps the game waiting
} // namespace FsMiiFace
