// Exercise the actual user runtime at its native syscall boundary.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define JOS_SYSCALL_DISPATCH test_call
#include "../user/windows/runtime.c"

long test_call(UINT64 nr, UINT64 a, UINT64 b, UINT64 c, UINT64 d, UINT64 e, UINT64 f) {
    (void)d; (void)e; (void)f;
    switch (nr) {
        case SYS_GETPID: return 42;
        case SYS_UPTIME_MS: return 500;
        case SYS_SLEEP_MS: assert(a == 3); return 0;
        case SYS_READ:
            assert(a == 0 && c == 5);
            memcpy((void*)b, "abc", 3);
            return 3;
        case SYS_WRITE:
            if (a == 2) return SYS_ERR_PIPE;
            assert(a == 1 && c == 3 && !memcmp((void*)b, "abc", 3));
            return 3;
        default: assert(0); return -1;
    }
}

int main(void) {
    const char* args[] = {"test.exe", "one two", "", "a\"b", "c d\\"};
    build_command_line(5, args);
    assert(!strcmp(GetCommandLineA(), "test.exe \"one two\" \"\" \"a\\\"b\" \"c d\\\\\""));
    char buf[5];
    UINT32 done = 0;
    assert(GetCurrentProcessId() == 42 && GetTickCount64() == 500);
    Sleep(3);
    assert(ReadFile(GetStdHandle((UINT32)-10), buf, 5, &done, 0) && done == 3);
    assert(WriteFile(GetStdHandle((UINT32)-11), buf, done, &done, 0) && done == 3);
    assert(!WriteFile(GetStdHandle((UINT32)-12), buf, done, &done, 0));
    assert(!done && GetLastError() == 109);
    assert(!ReadFile(2, buf, 5, &done, 0) && GetLastError() == 6);
    assert(!WriteFile(2, buf, 5, &done, buf) && GetLastError() == 87);
    SetLastError(15);
    assert(GetLastError() == 15);
    puts("Windows user runtime tests passed");
    return 0;
}
