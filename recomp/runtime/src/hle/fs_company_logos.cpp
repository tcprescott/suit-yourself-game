// The two company logos at startup go by faster, and one press skips what is left of them.
//
// Each logo stayed for four seconds: half a second to fade in, three to look at, half a second to fade out. Now it is
// half a second of each. In the original a press ended only the logo on screen.
//
// Addresses are Fortune Street USA's (ST7E01 rev 0), named after main.sel. 0xF....... means 0x8........
#include <cstdint>

#include "abi_bridge.h"
#include "guest_function_imports.h"
#include "memory.h"

namespace {
// Strap::CompanyLogo: its state, the time in that state in thirtieths of a second, and four Key::Controls, each with
// the buttons that were just pressed. The states: 2 and 4 show a logo, 3 and 5 fade it out, 6 is the end.
constexpr uint32_t kState = 0x188, kTime = 0x190;
constexpr uint32_t kControls = 0x28, kControlSize = 0x54, kPressed = 0xC, kAnyButton = 0x7FFF;
constexpr uint32_t kFirstLogo = 2, kSecondLogo = 4, kEnd = 6;

constexpr float kFadedIn = 15.0f;     // the original takes no press before this either
constexpr float kLongEnough = 30.0f;
constexpr float kFadeOut = 105.0f;    // when the original stops showing a logo

bool g_skip = false;

bool ButtonPressed(uint32_t logos) {
    for (uint32_t i = 0; i < 4; ++i)
        if (Memory::Read16(logos + kControls + i * kControlSize + kPressed) & kAnyButton) return true;
    return false;
}
} // namespace

// Strap::CompanyLogo::exec, once for each picture. A state's first turn has a time of 0, and puts the logo on screen.
extern "C" void FS_CompanyLogos(CpuContext* ctx) {
    static const auto next = ::GuestFunctions::NextTranslation(0x80219D24u);
    const uint32_t logos = ctx->gpr[3];
    const uint32_t state = Memory::Read32(logos + kState);
    if (state < kFirstLogo) g_skip = false;
    if (state == kFirstLogo || state == kSecondLogo) {
        const float time = Memory::ReadFloat32(logos + kTime);
        if (time == 0.0f) {
            if (g_skip && state == kSecondLogo) Memory::Write32(logos + kState, kEnd);
        } else if (time >= kLongEnough || (g_skip && time > kFadedIn)) {
            Memory::WriteFloat32(logos + kTime, kFadeOut);
        }
    }
    (*next)(ctx);
    if (state >= kFirstLogo && ButtonPressed(logos)) g_skip = true;
}
REGISTER_NATIVE_WRAPPER_AS(0xF0219D24, FS_CompanyLogos, "FS_CompanyLogos");
