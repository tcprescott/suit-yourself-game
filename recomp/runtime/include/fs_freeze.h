#pragma once
// Notices when the game freezes, and writes down where, so that the next start can offer a report (docs/problem-reports.md).
// If the game goes on again, the note is taken away.
#include <string>
#include <string_view>

namespace FsFreeze {
// The game made a frame, or is paused and could go on. Main thread only; the first call starts the watch.
void Beat();
// The game read a file, on any thread.
void Loading();
// No more watching, from any thread: the program crashed, and its window about that waits for the player.
void Stop();
// The window looked at what the player did. Main thread only.
void WindowBeat();

// The note's name in the folder of the run. It begins like those about a crash, so a report has it too.
inline constexpr const char* kNote = "crash_freeze.txt";

// Freezes on purpose, for FS_TEST_CRASH=freeze, freeze-game or freeze-short. Returns only for other words, and after the short one.
void ForTest(std::string_view how);
} // namespace FsFreeze

// In main.cpp: the note itself, with the calls, the original game's registers and its calls.
void FsWriteFreezeNote(const char* file, std::string_view what, const std::string& calls);
void FsRemoveFreezeNote(const char* file);
