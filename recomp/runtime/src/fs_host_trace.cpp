#include "fs_host_trace.h"

#include "abi_bridge.h"
#include "fs_online_room.h"

#include "fs_freeze.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
// After windows.h.
#include <dbghelp.h>
#else
#include <chrono>
#include <cerrno>
#include <csetjmp>
#include <csignal>
#include <dlfcn.h>
#include <pthread.h>
#include <sys/mman.h>
#include <thread>
#ifdef __APPLE__
#include <execinfo.h>
#include <sys/ucontext.h>
#else
#include <elf.h>
#include <link.h>
#include <ucontext.h>
#include <unwind.h>
#endif
#endif

namespace FsHostTrace {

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

#ifndef __APPLE__
// What the program's own table of names says. What the system offers only knows the functions that other files may use, and on
// Windows it then names whichever of those comes before.
struct Name {
    std::uintptr_t at, size;
    std::uint32_t text;
};
std::vector<Name> g_names;
std::vector<char> g_texts;

#ifdef _WIN32
// PublicProducts.cmake has the linker write this table. It has no sizes.
void ReadNames() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    HANDLE const file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const auto read = [file](void* to, std::size_t bytes, std::uint64_t from) {
        LARGE_INTEGER at;
        at.QuadPart = static_cast<LONGLONG>(from);
        DWORD got = 0;
        return SetFilePointerEx(file, at, nullptr, FILE_BEGIN) && ReadFile(file, to, static_cast<DWORD>(bytes), &got, nullptr) && got == bytes;
    };
    IMAGE_DOS_HEADER dos;
    IMAGE_NT_HEADERS64 head;
    std::uint32_t texts = 0;
    if (read(&dos, sizeof dos, 0) && read(&head, sizeof head, static_cast<std::uint64_t>(dos.e_lfanew)) && head.FileHeader.PointerToSymbolTable != 0) {
        const std::size_t count = head.FileHeader.NumberOfSymbols;
        const std::uint64_t table = head.FileHeader.PointerToSymbolTable, after = table + count * sizeof(IMAGE_SYMBOL);
        std::vector<IMAGE_SECTION_HEADER> parts(head.FileHeader.NumberOfSections);
        std::vector<IMAGE_SYMBOL> symbols(count);
        if (read(parts.data(), parts.size() * sizeof(IMAGE_SECTION_HEADER), static_cast<std::uint64_t>(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + head.FileHeader.SizeOfOptionalHeader) &&
            read(symbols.data(), count * sizeof(IMAGE_SYMBOL), table) && read(&texts, sizeof texts, after)) {
            // Names of up to eight letters are in the table itself, and go behind the others.
            g_texts.resize(texts + 1);
            if (!read(g_texts.data(), texts, after)) g_texts.assign(1, 0);
            for (std::size_t i = 0; i < count; i += 1u + symbols[i].NumberOfAuxSymbols) {
                const IMAGE_SYMBOL& symbol = symbols[i];
                if (symbol.SectionNumber < 1 || static_cast<std::size_t>(symbol.SectionNumber) > parts.size()) continue;
                const auto& part = parts[static_cast<std::size_t>(symbol.SectionNumber) - 1];
                // Functions, and the marks that assembly code has in their place.
                if ((part.Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 || (!ISFCN(symbol.Type) && symbol.StorageClass != IMAGE_SYM_CLASS_EXTERNAL)) continue;
                std::uint32_t text = symbol.N.Name.Long;
                if (symbol.N.Name.Short != 0) {
                    text = static_cast<std::uint32_t>(g_texts.size());
                    const auto* const name = reinterpret_cast<const char*>(symbol.N.ShortName);
                    g_texts.insert(g_texts.end(), name, name + strnlen(name, sizeof symbol.N.ShortName));
                    g_texts.push_back(0);
                }
                if (text < g_texts.size()) g_names.push_back({part.VirtualAddress + symbol.Value, 0, text});
            }
        }
    }
    CloseHandle(file);
}
#else
void ReadNames() {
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
}
#endif

// The name at an address counted from the beginning of the program, and how far into it that is.
const char* OwnName(std::uintptr_t address, std::uintptr_t& into) {
    static const bool read = [] {
        ReadNames();
        std::stable_sort(g_names.begin(), g_names.end(), [](const Name& a, const Name& b) { return a.at < b.at; });
        for (std::size_t i = 0; i + 1 < g_names.size(); ++i)
            if (g_names[i].size == 0) g_names[i].size = g_names[i + 1].at - g_names[i].at;
        return true;
    }();
    (void)read;
    auto next = std::upper_bound(g_names.begin(), g_names.end(), address, [](std::uintptr_t at, const Name& name) { return at < name.at; });
    if (next == g_names.begin()) return nullptr;
    --next;
    into = address - next->at;
    return into < std::max<std::uintptr_t>(next->size, 1) ? g_texts.data() + next->text : nullptr;
}
#endif

// "!name + 0x12"
std::string Called(const char* name, std::uintptr_t into) {
    int wrong = 0;
    char number[32];
    char* const plain = abi::__cxa_demangle(name, nullptr, nullptr, &wrong);
    std::snprintf(number, sizeof number, " + 0x%llx", static_cast<unsigned long long>(into));
    const std::string out = std::string("!") + (wrong == 0 && plain != nullptr ? plain : name) + number;
    std::free(plain);
    return out;
}

// A function of the original game. The list of those only knows where each begins, so it can't tell when it's another one.
std::string OfTheGame(std::uintptr_t look, bool named, std::uintptr_t into) {
    const auto game = FindTranslatedFunctionByHostAddress(look);
    if (!game || game->address == 0 || (named && reinterpret_cast<std::uintptr_t>(game->entryPoint) + into != look)) return {};
    char number[32];
    std::snprintf(number, sizeof number, ", game 0x%08X", game->address);
    return number;
}
} // namespace

#ifndef _WIN32
namespace {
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
    if (name != nullptr) out += Called(name, into);
    std::snprintf(number, sizeof number, " (file+0x%llx", static_cast<unsigned long long>(inside));
    out += number;
    if (own) out += OfTheGame(look, name != nullptr, into);
    return out + ")";
}

std::string Written(const Calls& calls) {
    std::string out = "[runtime] host stack (most recent call first):\n";
    for (std::size_t i = 0; i < calls.count; ++i) {
        char number[16];
        std::snprintf(number, sizeof number, "  [%02d] ", static_cast<int>(i));
        out += number + Describe(calls.at[i], i == 0 && calls.first) + "\n";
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
    return Written(g_calls);
}

namespace {
// Fills g_calls with the way to where the signal came. Takes no memory.
void Follow(void* signalContext) {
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
}

pthread_t g_main;
std::atomic_bool g_mainKnown{false}, g_mainAsked{false}, g_mainTold{false};

// Runs on the main thread, in the middle of whatever it does. So it only notes numbers, and the thread that asked writes them out.
void Tell(int, siginfo_t*, void* signalContext) {
    const int error = errno;
    if (g_mainAsked.exchange(false)) {
        Follow(signalContext);
        g_mainTold = true;
    }
    errno = error;
}
} // namespace

std::string At(void* signalContext) {
    if (signalContext == nullptr) return Here();
    Follow(signalContext);
    return Written(g_calls);
}

void RememberMainThread() {
    struct sigaction action {};
    action.sa_sigaction = Tell;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGUSR2, &action, nullptr);
    g_main = pthread_self();
    g_mainKnown = true;
}

std::string OfMainThread() {
    if (!g_mainKnown) return {};
    g_mainTold = false;
    g_mainAsked = true;
    if (pthread_kill(g_main, SIGUSR2) == 0) {
        for (int i = 0; i < 200 && !g_mainTold; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (g_mainTold) return Written(Calls(g_calls));
    g_mainAsked = false;
    return "[runtime] the main thread doesn't answer, not even to the system\n";
}
#else // _WIN32
std::string Describe(std::uintptr_t address, bool exact) {
    const std::uintptr_t look = exact || address == 0 ? address : address - 1;
    char number[64];
    HMODULE file = nullptr;
    if (address == 0 || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(look), &file)) {
        std::snprintf(number, sizeof number, "0x%llX, in no program file", static_cast<unsigned long long>(address));
        return number;
    }
    std::array<char, 1024> path{};
    GetModuleFileNameA(file, path.data(), static_cast<DWORD>(path.size()) - 1);
    const char* const folder = std::strrchr(path.data(), '\\');
    std::string out = folder != nullptr ? folder + 1 : path.data();
    const auto base = reinterpret_cast<std::uintptr_t>(file);
    const bool own = file == GetModuleHandleW(nullptr);
    DWORD64 image = 0;
    const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(look, &image, nullptr);
    const char* name = nullptr;
    std::uintptr_t into = 0;
    if (own) {
        name = OwnName(look - base, into);
        // The system knows where each function begins, so a name from before that belongs to another one.
        if (name != nullptr && function != nullptr && into > look - base - function->BeginAddress) name = nullptr;
    } else {
        static const bool ready = [] {
            SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
            SymInitialize(GetCurrentProcess(), nullptr, TRUE);    // fails if somebody did it already, and then it's ready too
            return true;
        }();
        (void)ready;
        alignas(SYMBOL_INFO) static std::array<char, sizeof(SYMBOL_INFO) + MAX_SYM_NAME> room;
        auto* const symbol = reinterpret_cast<SYMBOL_INFO*>(room.data());
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 after = 0;
        // Of the system's files only the functions for others have a name here. One without an entry is a few bytes long.
        if (SymFromAddr(GetCurrentProcess(), look, &after, symbol) && after <= (function != nullptr ? look - image - function->BeginAddress : 32)) name = symbol->Name, into = after;
    }
    if (name != nullptr) out += Called(name, into);
    std::snprintf(number, sizeof number, " (module+0x%llX", static_cast<unsigned long long>(look - base));
    out += number;
    if (own) out += OfTheGame(look, name != nullptr, into);
    return out + ")";
}

namespace {
HANDLE g_main = nullptr;

// The calls of a thread that is stopped. Takes no memory, because that thread may be holding the lock for it.
Calls Follow(CONTEXT context) {
    Calls calls;
    calls.first = true;
    MEMORY_BASIC_INFORMATION stack{};
    VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &stack, sizeof stack);
    const auto end = reinterpret_cast<std::uintptr_t>(stack.BaseAddress) + stack.RegionSize;
    while (calls.count < kMost && context.Rip != 0) {
        calls.add(context.Rip);
        if (context.Rsp % 8 != 0 || context.Rsp < reinterpret_cast<std::uintptr_t>(stack.BaseAddress) || context.Rsp + 8 > end) break;
        DWORD64 image = 0;
        if (const PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &image, nullptr)) {
            void* handler = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler, &frame, nullptr);
        } else {
            context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
            context.Rsp += 8;
        }
    }
    return calls;
}
} // namespace

void RememberMainThread() {
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main, THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0);
}

std::string OfMainThread() {
    if (g_main == nullptr || SuspendThread(g_main) == static_cast<DWORD>(-1)) return {};
    alignas(16) CONTEXT context{};
    context.ContextFlags = CONTEXT_FULL;
    Calls calls;
    if (GetThreadContext(g_main, &context)) calls = Follow(context);
    ResumeThread(g_main);
    std::string out = "[runtime] host stack (most recent call first):\n";
    for (std::size_t i = 0; i < calls.count; ++i) {
        char number[16];
        std::snprintf(number, sizeof number, "  [%02d] ", static_cast<int>(i));
        out += number + Describe(calls.at[i], i == 0) + "\n";
    }
    return out;
}
#endif // _WIN32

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
    FsFreeze::ForTest(how);
    TestCrash(how);
}

} // namespace FsHostTrace
