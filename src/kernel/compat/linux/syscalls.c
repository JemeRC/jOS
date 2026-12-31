// Linux LP64 adapter. Tables contain operation IDs plus one because native
// SYS_EXIT is zero and unassigned Linux numbers must return ENOSYS.
#include <compat/linux/syscalls.h>

#ifndef JOS_TEST_LINUX_X64
#include <arch/user_abi.h>
#define LINUX_ABI_X64 ARCH_LINUX_X64
#else
#define LINUX_ABI_X64 JOS_TEST_LINUX_X64
#endif

// These table entries need argument or flag translation before dispatch.
enum { LINUX_DUP = SYS_COUNT, LINUX_DUP3, LINUX_OPENAT };
enum {
    LINUX_TRUNC = 01000, LINUX_APPEND = 02000, LINUX_CLOEXEC = 02000000,
    LINUX_F_DUPFD_CLOEXEC = 1030
};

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
    int cloexec = 0;
    if (op == SYS_OPEN || op == LINUX_OPENAT) {
        // Only existing paths. Never forward a Linux bitmask to the native VFS.
        // openat is relative to the current working directory (AT_FDCWD).
        if (op == LINUX_OPENAT) {
            op = SYS_OPEN;
            if ((UINT32)a != (UINT32)-100) return -38;
            a = b;
            b = c;
        }
        UINT32 flags = (UINT32)b;
        if ((flags & ~(3U | LINUX_APPEND | LINUX_TRUNC | LINUX_CLOEXEC)) ||
            (flags & 3U) == 3U) return -22;
        static const UINT32 access[] = { SYS_O_RDONLY, SYS_O_WRONLY, SYS_O_RDWR };
        b = access[flags & 3U];
        if ((flags & LINUX_TRUNC) && b == SYS_O_RDONLY) return -22;
        if (flags & LINUX_TRUNC) b |= SYS_O_TRUNC;
        if (flags & LINUX_APPEND) b |= SYS_O_APPEND;
        cloexec = flags & LINUX_CLOEXEC;
        c = 0;
    } else if (op == LINUX_DUP) {
        op = SYS_FCNTL;
        b = SYS_F_DUPFD;
        c = 0;
    } else if (op == LINUX_DUP3) {
        if ((UINT32)a == (UINT32)b || ((UINT32)c & ~LINUX_CLOEXEC)) return -22;
        cloexec = (UINT32)c & LINUX_CLOEXEC;
        op = SYS_DUP2;
        c = 0;
    } else if (op == SYS_FCNTL) {
        // Never pass an unknown Linux command or flag through unchanged.
        switch ((UINT32)b) {
            case LINUX_F_DUPFD_CLOEXEC:
                cloexec = 1;
                b = SYS_F_DUPFD;
                break;
            case 0: b = SYS_F_DUPFD; break;
            case 1: b = SYS_F_GETFD; c = 0; break;
            case 2: b = SYS_F_SETFD; c = (c & 1U) ? SYS_FD_CLOEXEC : 0; break;
            case 3: b = SYS_F_GETFL; c = 0; break;
            case 4:
                if (c & ~(UINT64)(3U | LINUX_APPEND)) return -22;
                b = SYS_F_SETFL;
                c = c & LINUX_APPEND ? SYS_O_APPEND : 0;
                break;
            default: return -22;
        }
    }
    if (op == SYS_EXIT) a &= 255U;
#if !LINUX_ABI_X64
    if (op == SYS_PIPE && (UINT32)b) return -22; // pipe2 supports flags=0
#endif
    long rc = syscall_user_operation(op, a, b, c);
    if (cloexec && rc >= 0) {
        // A task owns its descriptor table exclusively. A future shared
        // table will need the bit set inside the allocation critical section.
        long status = syscall_user_operation(SYS_FCNTL, rc, SYS_F_SETFD, SYS_FD_CLOEXEC);
        if (status < 0) {
            syscall_user_operation(SYS_CLOSE, rc, 0, 0);
            return linux_error(status);
        }
    }
    if (op == SYS_FCNTL && rc >= 0) {
        if (b == SYS_F_GETFD) return (rc & SYS_FD_CLOEXEC) ? 1 : 0;
        if (b == SYS_F_GETFL) {
            long mode = (rc & SYS_O_RDWR) == SYS_O_RDWR ? 2 : (rc & SYS_O_WRONLY) ? 1 : 0;
            return mode | ((rc & SYS_O_APPEND) ? LINUX_APPEND : 0);
        }
    }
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
