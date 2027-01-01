// FS_TEST_STATE=FILE: the game writes down what it is doing, so a test can follow it without looking at pictures.
#pragma once

#include <string>

namespace FsTestState {
void EveryFrame();
// Words that we draw ourselves, in UTF-8. Call it in every frame of the game in which they show; the place is about their
// middle, 0 to 1 across the picture from the top left.
void Note(const std::string& words, float x, float y);
}
