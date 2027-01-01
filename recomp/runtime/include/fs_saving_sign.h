// The sign that the game is saving: the game's own Suit Yourself card turns in the bottom right corner of the picture.
#pragma once

namespace FsSavingSign {
void Began();     // a save starts
void GoesOn();    // it isn't done yet; each frame until it is
void Draw();      // over the finished picture, each frame; nothing if nothing is being saved
} // namespace FsSavingSign
