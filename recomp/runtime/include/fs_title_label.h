// The small "Suit Yourself" label with the build's name on the title screen.
#pragma once

namespace FsTitleLabel {

// Call once per game frame, on the game thread: looks at which screen the game is on.
void Update();
// Draws the label if it belongs on screen now. Call while an ImGui frame is open.
void Draw();

} // namespace FsTitleLabel
