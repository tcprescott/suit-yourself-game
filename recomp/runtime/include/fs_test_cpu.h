// For tests: with FS_TEST_CPU=1, the game's own computer player decides for every person who plays on this copy.
// See recomp/docs/test-cpu.md.
#pragma once

namespace FsTestCpu {

bool On();

// Before each frame of a match, ahead of FsSeats::BeforeFrame.
void BeforeFrame();

} // namespace FsTestCpu
