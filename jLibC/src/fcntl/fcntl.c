// File: ./jLibC/src/fcntl/fcntl.c
// ==============================================================================
// jLibC File Control Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements POSIX open(), creat(), and the ENOSYS stub for
//              fcntl() over the jOS SYS_OPEN syscall.
// ==============================================================================

#include <fcntl.h>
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

int fcntl(int fd, int cmd, ...) {
    // Awaits kernel SYS_FCNTL support.
    (void)fd;
    (void)cmd;
    errno = ENOSYS;
    return -1;
}