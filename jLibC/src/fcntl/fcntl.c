// File: ./jLibC/src/fcntl/fcntl.c
// ==============================================================================
// jLibC File Control Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: File opening, descriptor duplication and status flags.
// ==============================================================================

#include <fcntl.h>
#include <stdarg.h>
#include <errno.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

// ==============================================================================
// 0. COMPILE-TIME ABI ALIGNMENT CHECKS
// ==============================================================================
// Guarantees fcntl.h flag bits stay synchronized with kernel syscall_abi.h.

_Static_assert((unsigned int)O_RDONLY  == SYS_O_RDONLY, "O_RDONLY mismatch");
_Static_assert((unsigned int)O_WRONLY  == SYS_O_WRONLY, "O_WRONLY mismatch");
_Static_assert((unsigned int)O_RDWR    == SYS_O_RDWR,   "O_RDWR mismatch");
_Static_assert((unsigned int)O_ACCMODE == SYS_O_RDWR,   "O_ACCMODE mismatch");
_Static_assert((unsigned int)O_CREAT   == SYS_O_CREAT,  "O_CREAT mismatch");
_Static_assert((unsigned int)O_TRUNC   == SYS_O_TRUNC,  "O_TRUNC mismatch");
_Static_assert((unsigned int)O_APPEND  == SYS_O_APPEND, "O_APPEND mismatch");
_Static_assert((unsigned int)O_EXCL    == SYS_O_EXCL,   "O_EXCL mismatch");


// ==============================================================================
// 1. FILE OPENING & CONTROL FUNCTIONS
// ==============================================================================

int open(const char* pathname, int flags, ...) {
    // Optional mode_t argument is accepted for POSIX compatibility and ignored
    // until jOS VFS stores and enforces permission bits.
    long ret = sys_open(pathname, (UINT32)flags);
    if (ret < 0L) {
        return (int)__jlibc_fail(ret);
    }
    return (int)ret;
}

int creat(const char* pathname, mode_t mode) {
    return open(pathname, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

_Static_assert(F_DUPFD == SYS_F_DUPFD && F_GETFD == SYS_F_GETFD &&
               F_SETFD == SYS_F_SETFD && F_GETFL == SYS_F_GETFL &&
               F_SETFL == SYS_F_SETFL && FD_CLOEXEC == SYS_FD_CLOEXEC,
               "fcntl ABI mismatch");

int fcntl(int fd, int cmd, ...) {
    int arg = 0;
    switch (cmd) {
        case F_GETFL:
        case F_GETFD:
            break;
        case F_DUPFD:
        case F_SETFD:
        case F_SETFL: {
            va_list args;
            va_start(args, cmd);
            arg = va_arg(args, int);
            va_end(args);
            break;
        }
        default:
            errno = EINVAL;
            return -1;
    }
    long rc = sys_fcntl(fd, cmd, arg);
    return rc < 0 ? (int)__jlibc_fail(rc) : (int)rc;
}
