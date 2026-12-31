// File: ./jLibC/src/errno/errno.c
// ==============================================================================
// jLibC Error Storage and Kernel Error Mapping Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Provides process-local storage backing the errno macro and
//              translates negative jOS SYS_ERR_* return codes to POSIX E* values.
// ==============================================================================

#include <errno.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

// ==============================================================================
// 0. ERRNO STORAGE
// ==============================================================================

// Single-threaded process global; move to TLS once multi-threading lands.
static int g_errno = 0;

int* __jlibc_errno_location(void) {
    return &g_errno;
}


// ==============================================================================
// 1. KERNEL SYS_ERR_* TO POSIX ERRNO TRANSLATION
// ==============================================================================

int __jlibc_sys_to_errno(long sys_ret) {
    if (sys_ret >= 0L) {
        return 0;
    }

    switch (sys_ret) {
        case SYS_ERR_INVAL:       return EINVAL;
        case SYS_ERR_NOENT:       return ENOENT;
        case SYS_ERR_EXIST:       return EEXIST;
        case SYS_ERR_ISDIR:       return EISDIR;
        case SYS_ERR_NOTDIR:      return ENOTDIR;
        case SYS_ERR_NOTEMPTY:    return ENOTEMPTY;
        case SYS_ERR_ACCESS:      return EACCES;
        case SYS_ERR_NOMEM:       return ENOMEM;
        case SYS_ERR_BUSY:        return EBUSY;
        case SYS_ERR_NAMETOOLONG: return ENAMETOOLONG;
        case SYS_ERR_NOSYS:       return ENOSYS;
        case SYS_ERR_FBIG:        return EFBIG;
        case SYS_ERR_NOSPC:       return ENOSPC;
        case SYS_ERR_BADF:        return EBADF;
        case SYS_ERR_MFILE:       return EMFILE;
        case SYS_ERR_PIPE:        return EPIPE;
        case SYS_ERR_SPIPE:       return ESPIPE;
        case SYS_ERR_ARCH:
        case SYS_ERR_ANDROID:
        case SYS_ERR_IOS:
        case SYS_ERR_DARWIN:
        case SYS_ERR_INSTALLER:
        case SYS_ERR_WINRT:
        case SYS_ERR_ABI:         return ENOEXEC;
        case SYS_ERR_FAULT:       return EFAULT;
        default:                  return EIO;
    }
}
