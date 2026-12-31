// Test the LP64 translation boundary without executing privileged traps.
#include <assert.h>
#include <stdio.h>
#include <compat/linux/syscalls.h>

static UINT64 op, arg[3];
static long reply;

long syscall_user_operation(UINT64 operation, UINT64 a, UINT64 b, UINT64 c) {
    op = operation;
    arg[0] = a;
    arg[1] = b;
    arg[2] = c;
    if (op == SYS_BRK && !a) return SYS_HEAP_BASE;
    return reply;
}

int main(void) {
#if JOS_TEST_LINUX_X64
    enum { READ=0, WRITE=1, CLOSE=3, SEEK=8, BRK=12, PIPE=22, YIELD=24,
           DUP=32, PID=39, EXIT=60, CWD=79, CD=80, PPID=110, GROUP=231 };
#else
    enum { CWD=17, DUP=23, CD=49, CLOSE=57, PIPE=59, SEEK=62, READ=63,
           WRITE=64, EXIT=93, GROUP=94, YIELD=124, PID=172, PPID=173, BRK=214 };
#endif
#if JOS_TEST_LINUX_X64
    const UINT64 openat_nr = 257;
    assert(!linux_dispatch(2, 128, 01001, 42));
    assert(op == SYS_OPEN && arg[0] == 128 && arg[1] == (SYS_O_WRONLY | SYS_O_TRUNC) && !arg[2]);
#else
    const UINT64 openat_nr = 56;
#endif
    assert(!linux_dispatch(openat_nr, (UINT32)-100, 128, 0));
    assert(op == SYS_OPEN && arg[0] == 128 && arg[1] == SYS_O_RDONLY && !arg[2]);
    assert(!linux_dispatch(openat_nr, (UINT64)-100, 42, 02002));
    assert(op == SYS_OPEN && arg[0] == 42 && arg[1] == (SYS_O_RDWR | SYS_O_APPEND));
    op = SYS_COUNT;
    assert(linux_dispatch(openat_nr, 3, 42, 0) == -38);
    assert(linux_dispatch(openat_nr, -100, 42, 0100) == -22);
    assert(linux_dispatch(openat_nr, -100, 42, 01000) == -22);
    assert(linux_dispatch(openat_nr, -100, 42, 3) == -22 && op == SYS_COUNT);
    // Native SYS_SPAWN is not a supported Linux syscall on either table.
    op = SYS_COUNT;
    assert(linux_dispatch(15, 0, 0, 0) == -38);
    assert(linux_dispatch(~0ULL, 0, 0, 0) == -38 && op == SYS_COUNT);
    const unsigned pairs[][2] = {
        {READ,SYS_READ}, {WRITE,SYS_WRITE}, {CLOSE,SYS_CLOSE}, {SEEK,SYS_SEEK},
        {PID,SYS_GETPID}, {PPID,SYS_GETPPID}, {YIELD,SYS_YIELD}, {CD,SYS_CHDIR}
    };
    for (unsigned i = 0; i < sizeof(pairs)/sizeof(pairs[0]); ++i) {
        assert(linux_dispatch(pairs[i][0], 4, 5, 6) == 0);
        assert(op == pairs[i][1] && arg[0] == 4 && arg[1] == 5 && arg[2] == 6);
    }
    assert(!linux_dispatch(EXIT, 257, 0, 0) && op == SYS_EXIT && arg[0] == 1);
    assert(!linux_dispatch(GROUP, 511, 0, 0) && op == SYS_EXIT && arg[0] == 255);
    assert(!linux_dispatch(DUP, 7, 5, 4) && op == SYS_FCNTL);
    assert(arg[0] == 7 && arg[1] == SYS_F_DUPFD && !arg[2]);
    assert(!linux_dispatch(PIPE, 1, 0, 0) && op == SYS_PIPE);
#if !JOS_TEST_LINUX_X64
    assert(linux_dispatch(PIPE, 1, 1, 0) == -22);
#endif
    reply = SYS_ERR_NOSPC;
    assert(linux_dispatch(WRITE, 1, 0, 1) == -28);
    reply = SYS_ERR_NOMEM;
    assert(linux_dispatch(BRK, ~0ULL, 0, 0) == SYS_HEAP_BASE && op == SYS_BRK);
    reply = SYS_ERR_NAMETOOLONG;
    assert(linux_dispatch(CWD, 1, 1, 0) == -34 && op == SYS_GETCWD);
    reply = 4;
    assert(linux_dispatch(CWD, 1, 5, 0) == 5);
    reply = SYS_ERR_BADF;
    assert(linux_dispatch(CLOSE, 99, 0, 0) == -9);
    reply = SYS_ERR_FAULT;
    assert(linux_dispatch(WRITE, 1, 0, 1) == -14);
    reply = SYS_ERR_PIPE;
    assert(linux_dispatch(WRITE, 1, 1, 1) == -32);
    puts("Linux ABI translation tests passed");
    return 0;
}
