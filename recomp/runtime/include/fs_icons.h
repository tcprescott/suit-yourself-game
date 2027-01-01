// Shows keys and mouse buttons where the game shows Wii Remote buttons, and switches when the player changes
// device. The game's pictures are recognized by their contents and swapped while drawing; its files and
// memory stay as they are. Everything here runs on the game thread.
#pragma once

#include <cstdint>

namespace FsIcons {

// The game is about to draw with this texture (a guest address, and size and format as in GXInitTexObj).
void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format);
// Call once per frame, after the buttons were read.
void Update();
// Whether the game's own icons are replaced at the moment.
bool Showing();

} // namespace FsIcons
