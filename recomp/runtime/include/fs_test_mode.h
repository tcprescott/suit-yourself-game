// Test mode: the game presses its own buttons and keeps a copy of its own sound, so it can be tested
// without controlling the desktop. Each part does nothing unless its environment variable is set.
// The pictures (FS_TEST_SHOTS) are taken in Aurora, and the mouse and keys (FS_TEST_INPUT) come from there too; see
// patches/aurora-test-mode.patch and patches/aurora-test-input.patch.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <ios>
#include <string>

namespace FsTestMode {

// Whether a script presses the buttons and wants to count as a Wii Remote (FS_TEST_REMOTE=1), to compare the picture
// with the original game's. Otherwise its presses count as the keyboard's, so a test sees what a player sees.
inline bool AsRemote() {
    static const bool on = std::getenv("FS_TEST_KEYS") != nullptr && std::getenv("FS_TEST_REMOTE") != nullptr;
    return on;
}

// FS_TEST_LEND=folder plays every match on the board in that folder, as online play does with the host's board.
inline const char* LentBoard() { return std::getenv("FS_TEST_LEND"); }

// FS_TEST_KEYS names a file holding "sequence buttons frames", with the buttons in hex. A new sequence
// number holds those buttons for that many frames. Call once per frame.
inline uint32_t Buttons() {
    static const char* const path = std::getenv("FS_TEST_KEYS");
    if (path == nullptr) return 0;
    static int last = 0;
    static int left = 0;
    static uint32_t held = 0;
    if (left > 0) {
        --left;
        return held;
    }
    int sequence = 0;
    int frames = 0;
    uint32_t buttons = 0;
    std::ifstream in(path);
    if (in >> sequence >> std::hex >> buttons >> std::dec >> frames && sequence != last) {
        last = sequence;
        held = buttons;
        left = frames;
    }
    return 0;
}

// FS_TEST_AUDIO=name writes the sound sent to the speakers to name.RATE.s16 (16-bit stereo, no header).
inline void Audio(const void* data, int bytes, unsigned rate) {
    static std::FILE* const file = [rate]() -> std::FILE* {
        const char* const name = std::getenv("FS_TEST_AUDIO");
        return name ? std::fopen((std::string(name) + "." + std::to_string(rate) + ".s16").c_str(), "wb") : nullptr;
    }();
    if (file == nullptr || bytes <= 0) return;
    std::fwrite(data, 1, static_cast<std::size_t>(bytes), file);
    std::fflush(file);
}

} // namespace FsTestMode
