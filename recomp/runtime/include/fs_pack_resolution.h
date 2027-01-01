// Raises the resolution while a texture pack is in use, because sharper textures hardly show at the game's own
// resolution. A resolution that the player chose always stays.
#pragma once

#include <string>

namespace FsPackResolution {

// What [textures] resolution in Config.toml says about [video] resolution_multiplier.
inline constexpr const char* kRaised = "raised"; // it went up for a texture pack
inline constexpr const char* kChosen = "chosen"; // the player chose it

struct State {
    float scale = 1.0f; // times the game's own resolution, or 0 to follow the window
    std::string origin; // one of the above, or nothing as long as neither happened
    bool operator==(const State&) const = default;
};

// The state after a pack was put in use, or the game's own textures were. `raised` is the resolution for packs.
inline State After(State now, bool pack, float raised) {
    if (pack && now.origin.empty() && now.scale == 1.0f) return {raised, kRaised};
    if (!pack && now.origin == kRaised) return {now.scale == raised ? 1.0f : now.scale, ""};
    return now;
}

void PackChanged(bool inUse); // on the game thread, between two frames
void PlayerChose();

} // namespace FsPackResolution
