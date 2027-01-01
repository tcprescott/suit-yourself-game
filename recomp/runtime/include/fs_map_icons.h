// Shows our own icons on the small board map, sharp at any resolution. The game's pictures are recognized by their
// contents and swapped while drawing; its files stay as they are. Everything here runs on the game thread.
#pragma once

#include <cstdint>

namespace FsMapIcons {

// The game is about to draw with this texture (a guest address, and size and format as in GXInitTexObj).
void TextureUsed(uint32_t address, uint32_t width, uint32_t height, uint32_t format);
// Call once per frame.
void Update();
// Gives squares that share another square's icon in the original one of their own. `map` is a Game::MiniMapMap that has
// just been refreshed.
void ChooseIcons(uint32_t map);

} // namespace FsMapIcons
