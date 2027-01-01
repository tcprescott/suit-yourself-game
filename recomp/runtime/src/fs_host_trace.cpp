#include "fs_host_trace.h"

#include "abi_bridge.h"
#include "fs_online_room.h"

#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <algorithm>
#include <array>
#include <atomic>
#include <csetjmp>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <cxxabi.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>
#include <vector>
#ifdef __APPLE__
#include <execinfo.h>
#include <sys/ucontext.h>
#else
#include <elf.h>
#include <fstream>
#include <link.h>
#include <ucontext.h>
#include <unwind.h>
#endif
#endif

namespace FsHostTrace {

#ifndef _WIN32
namespace {
constexpr std::size_t kMost = 64;

struct Calls {
    std::array<std::uintptr_t, kMost> at{};
    std::size_t count = 0;
    // The first is where it stopped; the others are where a call comes back to, which can already be the next function.
    bool first = false;
    void add(std::uintptr_t address) {
        if (count < kMost) at[count++] = address;
    }
};

Calls g_calls;
sigjmp_buf g_stop;
std::atomic_bool g_tracing{false};
pthread_t g_thread;

// Fills g_calls. A fault on the way ends it with what is there.
template <typename Walk>
void Guarded(const Walk& walk) {
    g_calls = {};
    sigset_t faults, before;
    sigemptyset(&faults);
    sigaddset(&faults, SIGSEGV);
    sigaddset(&faults, SIGBUS);
    pthread_sigmask(SIG_UNBLOCK, &faults, &before);    // in a handler they are blocked, and then a second one ends the program
    g_thread = pthread_self();
    if (sigsetjmp(g_stop, 1) == 0) {
        g_tracing = true;
        walk();
    }
    g_tracing = false;
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

#ifndef __APPLE__
// What the program's own table of names says; dladdr only knows those that other files may use.
struct Name {
    std::uintptr_t at, size;
    std::uint32_t text;
};
std::vector<Name> g_names;
std::vector<char> g_texts;

void ReadNames() {
    static bool done = false;
    if (std::exchange(done, true)) return;
    std::ifstream file("/proc/self/exe", std::ios::binary);
    const auto read = [&file](auto* to, std::size_t bytes, std::uint64_t from) {
        return static_cast<bool>(file.seekg(static_cast<std::streamoff>(from)).read(reinterpret_cast<char*>(to), static_cast<std::streamsize>(bytes)));
    };
    ElfW(Ehdr) head;
    if (!read(&head, sizeof head, 0) || head.e_shentsize != sizeof(ElfW(Shdr))) return;
    std::vector<ElfW(Shdr)> parts(head.e_shnum);
    if (!read(parts.data(), parts.size() * sizeof(ElfW(Shdr)), head.e_shoff)) return;
    for (const auto& part : parts) {
        if (part.sh_type != SHT_SYMTAB || part.sh_link >= parts.size()) continue;
        std::vector<ElfW(Sym)> symbols(part.sh_size / sizeof(ElfW(Sym)));
        g_texts.resize(parts[part.sh_link].sh_size + 1);
        if (!read(symbols.data(), symbols.size() * sizeof(ElfW(Sym)), part.sh_offset) ||
            !read(g_texts.data(), g_texts.size() - 1, parts[part.sh_link].sh_offset)) return;
        for (const auto& symbol : symbols)
            if ((symbol.st_info & 15) == STT_FUNC && symbol.st_value != 0 && symbol.st_name < g_texts.size()) g_names.push_back({symbol.st_value, symbol.st_size, symbol.st_name});
    }
    std::sort(g_names.begin(), g_names.end(), [](const Name& a, const Name& b) { return a.at < b.at; });
}

// The name at an address counted from the beginning of the program, and how far into it that is.
const char* OwnName(std::uintptr_t address, std::uintptr_t& into) {
    ReadNames();
    auto next = std::upper_bound(g_names.begin(), g_names.end(), address, [](std::uintptr_t at, const Name& name) { return at < name.at; });
    if (next == g_names.begin()) return nullptr;
    --next;
    into = address - next->at;
    return into < std::max<std::uintptr_t>(next->size, 1) ? g_texts.data() + next->text : nullptr;
}
#endif

std::string Describe(std::uintptr_t address, bool exact) {
    char number[64];
    // One less, so that a call at the very end of a function isn't taken for the next one.
    const std::uintptr_t look = exact || address == 0 ? address : address - 1;
    Dl_info info{};
    if (address == 0 || dladdr(reinterpret_cast<void*>(look), &info) == 0 || info.dli_fname == nullptr) {
        std::snprintf(number, sizeof number, "0x%llx, in no program file", static_cast<unsigned long long>(address));
        return number;
    }
    const char* file = std::strrchr(info.dli_fname, '/');
    std::string out = file != nullptr ? file + 1 : info.dli_fname;
    const std::uintptr_t inside = look - reinterpret_cast<std::uintptr_t>(info.dli_fbase);
    const char* name = info.dli_sname;
    std::uintptr_t into = name != nullptr ? look - reinterpret_cast<std::uintptr_t>(info.dli_saddr) : 0;
    Dl_info program{};
    const bool own = dladdr(reinterpret_cast<void*>(&PrepareStack), &program) != 0 && program.dli_fbase == info.dli_fbase;
#ifndef __APPLE__
    if (own) {
        std::uintptr_t ownInto = 0;
        if (const char* better = OwnName(inside, ownInto)) name = better, into = ownInto;
    }
#endif
    if (name != nullptr) {
        int wrong = 0;
        char* plain = abi::__cxa_demangle(name, nullptr, nullptr, &wrong);
        std::snprintf(number, sizeof number, " + 0x%llx", static_cast<unsigned long long>(into));
        out += std::string("!") + (wrong == 0 && plain != nullptr ? plain : name) + number;
        std::free(plain);
    }
    std::snprintf(number, sizeof number, " (file+0x%llx", static_cast<unsigned long long>(inside));
    out += number;
    // A function of the original game. The list of those only knows where each begins, so it can't tell when it's another one.
    if (const auto game = own ? FindTranslatedFunctionByHostAddress(look) : std::nullopt;
        game && game->address != 0 && (name == nullptr || reinterpret_cast<std::uintptr_t>(game->entryPoint) + into == look)) {
        std::snprintf(number, sizeof number, ", game 0x%08X", game->address);
        out += number;
    }
    return out + ")";
}

std::string Written() {
    std::string out = "[runtime] host stack (most recent call first):\n";
    for (std::size_t i = 0; i < g_calls.count; ++i) {
        char number[16];
        std::snprintf(number, sizeof number, "  [%02d] ", static_cast<int>(i));
        out += number + Describe(g_calls.at[i], i == 0 && g_calls.first) + "\n";
    }
    return out;
}

#ifndef __APPLE__
_Unwind_Reason_Code Step(_Unwind_Context* context, void* calls) {
    if (_Unwind_GetIP(context) == 0) return _URC_END_OF_STACK;
    static_cast<Calls*>(calls)->add(_Unwind_GetIP(context));
    return static_cast<Calls*>(calls)->count < kMost ? _URC_NO_REASON : _URC_END_OF_STACK;
}
#endif
} // namespace

void LeaveIfTracing() {
    if (g_tracing && pthread_equal(g_thread, pthread_self())) siglongjmp(g_stop, 1);
}

std::string Here() {
    Guarded([] {
#ifdef __APPLE__
        std::array<void*, kMost> found{};
        const int count = backtrace(found.data(), static_cast<int>(found.size()));
        for (int i = 0; i < count; ++i) g_calls.add(reinterpret_cast<std::uintptr_t>(found[static_cast<std::size_t>(i)]));
#else
        _Unwind_Backtrace(Step, &g_calls);
#endif
    });
    return Written();
}

std::string At(void* signalContext) {
    if (signalContext == nullptr) return Here();
    const auto* context = static_cast<ucontext_t*>(signalContext);
#ifdef __APPLE__
#ifdef __arm64__
    const auto& state = context->uc_mcontext->__ss;
    const std::uintptr_t pc = __darwin_arm_thread_state64_get_pc(state), lr = __darwin_arm_thread_state64_get_lr(state);
    std::uintptr_t frame = __darwin_arm_thread_state64_get_fp(state);
#else
    const std::uintptr_t pc = context->uc_mcontext->__ss.__rip, lr = 0;
    std::uintptr_t frame = context->uc_mcontext->__ss.__rbp;
#endif
    Guarded([&] {
        g_calls.first = true;
        g_calls.add(pc);
        // The function it stopped in may not have made a frame yet, or be none at all; then only this says who called it.
        if (lr != 0) g_calls.add(lr);
        // Every function on a Mac keeps this chain: the frame before, and where it comes back to.
        while (g_calls.count < kMost && frame != 0 && frame % sizeof(void*) == 0) {
            const auto* pair = reinterpret_cast<const std::uintptr_t*>(frame);
            const std::uintptr_t before = pair[0], back = pair[1] & 0x7fffffffffffull;    // without a signature in the upper bits
            if (back == 0) break;
            if (g_calls.count != 2 || back != g_calls.at[1]) g_calls.add(back);
            if (before <= frame) break;
            frame = before;
        }
    });
#else
#if defined(__x86_64__)
    const auto pc = static_cast<std::uintptr_t>(context->uc_mcontext.gregs[REG_RIP]);
    const auto stack = static_cast<std::uintptr_t>(context->uc_mcontext.gregs[REG_RSP]);
#else
    const auto pc = static_cast<std::uintptr_t>(context->uc_mcontext.pc);
#endif
    Guarded([] { _Unwind_Backtrace(Step, &g_calls); });
    // It begins with this function and the handler. What counts begins where the signal came.
    const auto end = g_calls.at.begin() + static_cast<std::ptrdiff_t>(g_calls.count);
    if (const auto found = std::find(g_calls.at.begin(), end, pc); found != end && found + 1 != end) {
        g_calls.count = static_cast<std::size_t>(std::move(found, end, g_calls.at.begin()) - g_calls.at.begin());
        g_calls.first = true;
    } else {
        // A call to nowhere, such as through an empty pointer: only the caller is known, as the last thing on the stack.
        Guarded([&] {
            g_calls.first = true;
            g_calls.add(pc);
#if defined(__x86_64__)
            g_calls.add(*reinterpret_cast<const std::uintptr_t*>(stack));
#else
            g_calls.add(static_cast<std::uintptr_t>(context->uc_mcontext.regs[30]));
#endif
        });
    }
#endif
    return Written();
}
#endif // !_WIN32

void PrepareStack() {
#ifdef _WIN32
    ULONG bytes = 256 * 1024;    // what stays free for the notes
    SetThreadStackGuarantee(&bytes);
#else
    // Only what is used takes memory. Below it is a page that nothing may touch.
    constexpr std::size_t kSize = 8u << 20, kGuard = 64u << 10;
    void* memory = mmap(nullptr, kSize + kGuard, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (memory == MAP_FAILED) return;
    mprotect(memory, kGuard, PROT_NONE);
    stack_t stack{};
    stack.ss_sp = static_cast<char*>(memory) + kGuard;
    stack.ss_size = kSize;
    sigaltstack(&stack, nullptr);
#endif
}

namespace {
#if defined(__clang__)
#pragma clang diagnostic ignored "-Winfinite-recursion"
#endif
volatile int g_zero = 0;
[[gnu::noinline]] int TestOverflow(int depth) {
    volatile char room[1024];
    room[depth % 1024] = static_cast<char>(depth);
    return TestOverflow(depth + 1) + room[(depth + 1) % 1024];
}
[[gnu::noinline]] void TestCrash(std::string_view how) {
    if (how == "memory") *reinterpret_cast<volatile int*>(static_cast<std::uintptr_t>(g_zero) + 16) = 1;
    if (how == "call") reinterpret_cast<void (*)()>(static_cast<std::uintptr_t>(g_zero))();
    if (how == "abort") std::abort();
    if (how == "trap") __builtin_trap();
    if (how == "stack") g_zero = TestOverflow(g_zero);
    if (how == "exception") throw std::runtime_error("FS_TEST_CRASH");
    g_zero = 0;    // so that this function stays in the list of calls
}
} // namespace

void CrashForTest(bool start) {
    static const char* const wanted = std::getenv("FS_TEST_CRASH");
    if (wanted == nullptr) return;
    // HOW crashes some seconds after the game began, HOW-at-start before it.
    constexpr std::string_view kAtStart = "-at-start";
    std::string_view how = wanted;
    const bool atStart = how.ends_with(kAtStart);
    if (atStart) how.remove_suffix(kAtStart.size());
    static int calls = 0;
    if (atStart != start || (!start && ++calls < 5) || !OnlineRoom::Code().empty()) return;
    TestCrash(how);
}

} // namespace FsHostTrace
