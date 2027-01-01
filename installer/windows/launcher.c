/* "Suit Yourself.exe": runs the setup program (app\start.py) on the Python beside it, without a console window.
 * It passes on what it was started with. */
#include <windows.h>
#include <wchar.h>

static int fail(const wchar_t *text) {
    MessageBoxW(NULL, text, L"Suit Yourself", MB_ICONERROR);
    return 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR arguments, int show) {
    static wchar_t here[32768], command[65536];
    DWORD length = GetModuleFileNameW(NULL, here, 32768);
    wchar_t *end = wcsrchr(here, L'\\');
    if (!length || !end || length > 30000) return fail(L"Suit Yourself can't find its own folder.");
    *end = 0;
    swprintf(command, 65536, L"\"%ls\\python\\pythonw.exe\" -I -B -X utf8 \"%ls\\app\\start.py\" %ls", here, here, arguments);
    STARTUPINFOW start = {.cb = sizeof start};
    PROCESS_INFORMATION process;
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process))
        return fail(L"Some files of Suit Yourself are missing. Please install it again.");
    /* The new window may come to the front, as if this program had opened it. */
    AllowSetForegroundWindow(process.dwProcessId);
    /* A link can be for a game that runs already, which may then come to the front too. */
    if (!wcsncmp(arguments, L"--link ", 7)) AllowSetForegroundWindow(ASFW_ANY);
    DWORD code = 0;
    /* Only --disc is waited for: it is for scripts, which want to know how it went. */
    if (wcsstr(arguments, L"--disc")) {
        WaitForSingleObject(process.hProcess, INFINITE);
        GetExitCodeProcess(process.hProcess, &code);
    }
    return (int)code;
}
