// Linux LP64 adapter. Tables contain operation IDs plus one because native
// SYS_EXIT is zero and unassigned Linux numbers must return ENOSYS.
#include <compat/linux/syscalls.h>

#ifndef JOS_TEST_LINUX_X64
#include <arch/user_abi.h>
#define LINUX_ABI_X64 ARCH_LINUX_X64
#else
#define LINUX_ABI_X64 JOS_TEST_LINUX_X64
#endif

static const UINT8 operations[] = {
#if LINUX_ABI_X64
#include <compat/linux/x86_64.inc>
#else
#include <compat/linux/generic.inc>
#endif
};

static long linux_error(long rc) {
    switch (rc) {
        case SYS_ERR_INVAL:       return -22;
        case SYS_ERR_NOENT:       return -2;
        case SYS_ERR_EXIST:       return -17;
        case SYS_ERR_ISDIR:       return -21;
        case SYS_ERR_NOTDIR:      return -20;
        case SYS_ERR_NOTEMPTY:    return -39;
        case SYS_ERR_ACCESS:      return -13;
        case SYS_ERR_NOMEM:       return -12;
        case SYS_ERR_BUSY:        return -16;
        case SYS_ERR_NAMETOOLONG: return -36;
        case SYS_ERR_NOSYS:       return -38;
        case SYS_ERR_FBIG:        return -27;
        case SYS_ERR_NOSPC:       return -28;
        case SYS_ERR_BADF:        return -9;
        case SYS_ERR_MFILE:       return -24;
        case SYS_ERR_FAULT:       return -14;
        case SYS_ERR_PIPE:        return -32;
        case SYS_ERR_SPIPE:       return -29;
        default:                  return -5; // EIO
    }
}

long linux_dispatch(UINT64 nr, UINT64 a, UINT64 b, UINT64 c) {
    if (nr >= sizeof(operations) || !operations[nr]) return -38;
    UINT64 op = operations[nr] - 1U;
    if (op == SYS_OPEN) {
        // Only existing paths. Never forward a Linux bitmask to the native VFS.
        // openat is relative to the current working directory (AT_FDCWD).
        if (!LINUX_ABI_X64 || nr != 2) {
            if ((UINT32)a != (UINT32)-100) return -38;
            a = b;
            b = c;
        }
        UINT32 flags = (UINT32)b;
        if ((flags & ~(3U | 02000U | 01000U)) || (flags & 3U) == 3U) return -22;
        b = (flags & 3U) + 1U; // RDONLY, WRONLY, RDWR
        if ((flags & 01000U) && b == SYS_O_RDONLY) return -22;
        if (flags & 01000U) b |= SYS_O_TRUNC;
        if (flags & 02000U) b |= SYS_O_APPEND;
        c = 0;
    }
    if (op == SYS_EXIT) a &= 255U;
    if (op == SYS_FCNTL) {
        b = SYS_F_DUPFD;
        c = 0;
    }
#if !LINUX_ABI_X64
    if (op == SYS_PIPE && (UINT32)b) return -22; // pipe2 supports flags=0
#endif
    long rc = syscall_user_operation(op, a, b, c);
    if (op == SYS_BRK && rc < 0)
        return syscall_user_operation(SYS_BRK, 0, 0, 0);
    if (op == SYS_GETCWD) {
        if (rc == SYS_ERR_NAMETOOLONG) return -34; // ERANGE
        if (rc >= 0) return rc + 1; // Linux includes the terminating NUL.
    }
    if ((op == SYS_READ || op == SYS_WRITE) && rc == SYS_ERR_ACCESS)
        return -9; // Wrong descriptor access mode.
    return rc < 0 ? linux_error(rc) : rc;
}
