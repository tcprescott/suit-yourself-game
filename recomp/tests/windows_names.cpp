// Whether notes about a crash on Windows name the right functions. See windows_names.sh.
#include "abi_bridge.h"
#include "fs_host_trace.h"
#include "fs_online_room.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>

// Stand-ins for the rest of the game.
std::string OnlineRoom::Code() { return {}; }
std::optional<TranslatedFunctionInfo> FindTranslatedFunctionByHostAddress(std::uintptr_t) { return std::nullopt; }
namespace FsFreeze {
void ForTest(std::string_view) {}
} // namespace FsFreeze

static std::atomic_int g_stage{0};
static std::string g_here;
static int g_wrong = 0;

[[gnu::noinline]] int PublicBefore(int x) { return x + g_stage; }
namespace {
[[gnu::noinline]] int HiddenWait(int x) {
    g_stage = 1;
    while (g_stage == 1) {}
    return x + 1;
}
} // namespace
static __attribute__((noinline)) int StaticCaller(int x) { return HiddenWait(x) * 3; }
[[gnu::noinline]] int PublicCaller(int x) { return StaticCaller(x) + 2; }

static void Expect(const std::string& text, const char* wanted, bool there = true) {
    if ((text.find(wanted) != std::string::npos) == there) return;
    ++g_wrong;
    std::printf("%s: %s\n", there ? "missing" : "should not be there", wanted);
}

int main(int count, char**) {
    FsHostTrace::RememberMainThread();
    std::thread other([] {
        while (g_stage != 1) Sleep(1);
        g_here = FsHostTrace::OfMainThread();
        g_stage = 2;
    });
    const int result = PublicCaller(PublicBefore(count));
    other.join();
    std::printf("%s%d\n", g_here.c_str(), result);
    for (const char* name : {"HiddenWait(int)", "StaticCaller(int)", "!PublicCaller(int)", "!main"}) Expect(g_here, name);
    Expect(g_here, "PublicBefore", false);
    Expect(g_here, "module+0x");
    Expect(g_here, "\\", false);
    // Right at the beginning of a function, and where a call comes back to right behind the end of one.
    const auto at = reinterpret_cast<std::uintptr_t>(&PublicCaller);
    Expect(FsHostTrace::Describe(at, true), "!PublicCaller(int) + 0x0 ");
    Expect(FsHostTrace::Describe(at, false), "!PublicCaller", false);
    Expect(FsHostTrace::Describe(reinterpret_cast<std::uintptr_t>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "Sleep")) + 1, true), "module+0x");
    Expect(FsHostTrace::Describe(0, true), "no program file");
    std::puts(g_wrong == 0 ? "all passed" : "FAILED");
    return g_wrong != 0;
}
