// The game's memory for tests that have none: nothing is there to read or write. Only a test of the whole game uses it,
// see StartTest in hle/fs_online_room.cpp. With these, a test links without missing parts, so a function that the
// game's code newly calls stops the build with its name instead of crashing the test.
#pragma once
#include <cstdlib>

#include "guest_abi/exec_guard.h"
#include "guest_abi/memory_access.h"

namespace RecompMod { std::atomic<uint8_t> g_executableWriteGuardPages[kExecutableWriteGuardPageCount]{}; }
namespace MemoryInline {
PageEntry g_pageTable[kPageCount]{};
uintptr_t g_fullReadablePageBias[kPageCount]{};
uintptr_t g_fullWritablePageBias[kPageCount]{};
const SparseWritablePageTable* g_sparseWritablePageTables[kPageCount]{};
uint32_t Read32Slow(uint32_t) { std::abort(); }
void Write32Slow(uint32_t, uint32_t) { std::abort(); }
} // namespace MemoryInline
