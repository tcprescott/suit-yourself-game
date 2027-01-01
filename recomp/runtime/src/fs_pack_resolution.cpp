#include "fs_pack_resolution.h"

#include <aurora/gfx.h>
#include <toml.hpp>

#include "fs_settings.h"
#include "runtime_config.h"

namespace FsPackResolution {
namespace detail {

std::string& Origin() {
    static std::string origin = [] {
        try {
            const toml::value file = toml::parse(RuntimeConfigFile::ResolveConfigPath());
            if (file.contains("textures")) return toml::find_or<std::string>(file.at("textures"), "resolution", "");
        } catch (const std::exception&) {
            // No settings yet, or not readable.
        }
        return std::string();
    }();
    return origin;
}

void SetOrigin(const std::string& origin) {
    if (origin == Origin()) return;
    Origin() = origin;
    RuntimeConfigFile::WriteSetting("textures", "resolution", "\"" + origin + "\"");
}

// As sharp as the window can show. Graphics built into the processor would have to fill a 4K screen with that, so
// they get twice the original instead. Those of Apple's processors are fast enough.
float Raised() {
#if defined(__APPLE__)
    return 0.0f;
#else
    return aurora_has_own_graphics_card() ? 0.0f : 2.0f;
#endif
}

} // namespace detail

void PackChanged(bool inUse) {
    const State now{settings_overlay::ResolutionScale(), detail::Origin()};
    const State next = After(now, inUse, detail::Raised());
    if (next.scale != now.scale) settings_overlay::SetResolutionForPack(next.scale);
    detail::SetOrigin(next.origin);
}

void PlayerChose() { detail::SetOrigin(kChosen); }

} // namespace FsPackResolution
