// A CRT-free Windows console program. No jOS headers or native syscalls.
typedef unsigned int DWORD;
typedef void* HANDLE;

__declspec(dllimport) HANDLE GetStdHandle(DWORD);
__declspec(dllimport) char* GetCommandLineA(void);
__declspec(dllimport) int ReadFile(HANDLE, void*, DWORD, DWORD*, void*);
__declspec(dllimport) int WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) DWORD GetCurrentProcessId(void);
__declspec(dllimport) __attribute__((noreturn)) void ExitProcess(DWORD);

static int copy_mode(void) {
    const char* line = GetCommandLineA();
    const char* end = line;
    while (*end) end++;
    static const char suffix[] = " --copy";
    if (end - line < (int)sizeof(suffix) - 1) return 0;
    end -= sizeof(suffix) - 1;
    for (DWORD i = 0; i < sizeof(suffix) - 1; i++)
        if (end[i] != suffix[i]) return 0;
    return 1;
}

void start(void) {
    static const char message[] = "Windows PE32+ probe passed\n";
    DWORD count = 0;
    HANDLE output = GetStdHandle((DWORD)-11);
    if (copy_mode()) {
        HANDLE input = GetStdHandle((DWORD)-10);
        char buffer[256];
        for (;;) {
            DWORD n;
            if (!ReadFile(input, buffer, sizeof(buffer), &n, 0)) ExitProcess(2);
            if (!n) ExitProcess(0);
            DWORD sent = 0;
            while (sent < n) {
                if (!WriteFile(output, buffer + sent, n - sent, &count, 0) || !count)
                    ExitProcess(3);
                sent += count;
            }
        }
    }
    if (!GetCurrentProcessId() ||
        !WriteFile(output, message, sizeof(message) - 1, &count, 0) ||
        count != sizeof(message) - 1)
        ExitProcess(1);
    ExitProcess(0);
}
