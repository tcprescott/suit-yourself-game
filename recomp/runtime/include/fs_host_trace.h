#pragma once
// Where in our own code the program stopped, for the notes about a crash or a freeze. On Windows, main.cpp follows the calls after a
// crash, and this names them.
#include <cstdint>
#include <string>

namespace FsHostTrace {
// Call it once on the main thread: a crash because the stack is full can then be noted too, on every system.
void PrepareStack();

// Crashes on purpose, if FS_TEST_CRASH asks for it (see docs/problem-reports.md) and the game isn't online. Without that
// variable, which nothing in the game sets, it does nothing. `start`: the game hasn't begun yet.
void CrashForTest(bool start);

// The calls that the main thread is in right now, asked from another one. Once before, on the main thread: RememberMainThread.
void RememberMainThread();
std::string OfMainThread();

#ifdef _WIN32
// One line for one call. `exact`: it stopped right there, and isn't where a call comes back to.
std::string Describe(std::uintptr_t address, bool exact);
#else
// The calls that led here, or to the signal that this handler got. Names of functions and program files, never folders.
std::string Here();
std::string At(void* signalContext);

// First thing in the handler of a signal: following a broken stack can itself crash, and then only the rest of the calls is lost.
void LeaveIfTracing();
#endif
} // namespace FsHostTrace
