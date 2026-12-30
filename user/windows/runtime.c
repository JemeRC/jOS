// Runs in the PE process at user privilege. The jOS syscall ABI remains
// private to these wrappers. Only synchronous standard handles are exposed.
#include "../jos_user.h"
#include <winrt.h>

#if defined(__x86_64__)
#define WINAPI __attribute__((ms_abi))
#else
#define WINAPI
#endif

static UINT32 last_error;
static UINT32 WINAPI GetLastError(void) { return last_error; }
static void WINAPI SetLastError(UINT32 value) { last_error = value; }
static UINT32 WINAPI GetCurrentProcessId(void) { return (UINT32)sys_getpid(); }
static UINT64 WINAPI GetTickCount64(void) { return (UINT64)sys_uptime_ms(); }
static void WINAPI Sleep(UINT32 ms) { sys_sleep_ms(ms); }
static void WINAPI ExitProcess(UINT32 status) { sys_exit((int)status); }

static UINT64 WINAPI GetStdHandle(UINT32 number) {
    switch (number) {
        case (UINT32)-10: return 1;
        case (UINT32)-11: return 2;
        case (UINT32)-12: return 3;
        default: last_error = 87; return ~0ULL;
    }
}

static int transfer(int output, UINT64 handle, void* data, UINT32 len,
                    UINT32* count, void* async) {
    if (count) *count = 0;
    if (async || !count || (!data && len)) {
        last_error = 87; // ERROR_INVALID_PARAMETER
        return 0;
    }
    if (output ? (handle != 2 && handle != 3) : handle != 1) {
        last_error = 6; // ERROR_INVALID_HANDLE
        return 0;
    }
    int fd = (int)handle - 1;
    long n = output ? sys_write(fd, data, len) : sys_read(fd, data, len);
    if (n < 0) {
        last_error = n == SYS_ERR_PIPE ? 109 : n == SYS_ERR_BADF ? 6 : 31;
        return 0;
    }
    *count = (UINT32)n;
    return 1;
}

static int WINAPI WriteFile(UINT64 h, const void* p, UINT32 n, UINT32* done, void* async) {
    return transfer(1, h, (void*)p, n, done, async);
}

static int WINAPI ReadFile(UINT64 h, void* p, UINT32 n, UINT32* done, void* async) {
    return transfer(0, h, p, n, done, async);
}

// Each original byte can at most double when quoting backslashes and quotes.
static char command_line[SYS_ARGC_MAX * (2 * SYS_ARG_MAX + 3) + 1];
static char* WINAPI GetCommandLineA(void) { return command_line; }

static void build_command_line(UINT64 argc, const char* const* argv) {
    char* out = command_line;
    for (UINT64 i = 0; i < argc; i++) {
        if (i) *out++ = ' ';
        const char* s = argv[i];
        int quote = !*s;
        for (const char* q = s; *q; q++)
            if (*q == ' ' || *q == '\t' || *q == '"') quote = 1;
        if (quote) *out++ = '"';
        while (*s) {
            unsigned slashes = 0;
            while (*s == '\\') { slashes++; s++; }
            if (*s == '"' || (!*s && quote)) slashes *= 2;
            if (*s == '"') slashes++;
            for (unsigned j = 0; j < slashes; j++) *out++ = '\\';
            if (*s) *out++ = *s++;
        }
        if (quote) *out++ = '"';
    }
    *out = 0;
}

typedef UINT32 (WINAPI *WindowsEntry)(void);

__attribute__((noreturn))
void win_start(const UINT64* stack) {
    WindowsEntry entry = (WindowsEntry)stack[0];
    build_command_line(stack[1], (const char* const*)(stack + 2));
    sys_exit((int)entry());
}

#define EXPORT(name) (UINT64)&name,
__attribute__((used, section(".exports")))
const UINT64 win_exports[] = { WINRT_API(EXPORT) };
