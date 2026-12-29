// File: ./jLibC/src/internal/errno_internal.h
// ==============================================================================
// jLibC Internal Errno Translation Helpers
// Target:      jLibC internal (not installed as a public user header)
// Description: Translates negative jOS kernel SYS_ERR_* return values into
//              positive POSIX errno constants and provides the __jlibc_fail()
//              convenience wrapper used by syscall-backed modules.
// ==============================================================================

#ifndef JLIBC_INTERNAL_ERRNO_H
#define JLIBC_INTERNAL_ERRNO_H

#include <errno.h>

// Maps a negative SYS_ERR_* return code to a positive POSIX E* constant.
// Returns 0 for non-negative values and EIO for unrecognized negative codes.
int __jlibc_sys_to_errno(long sys_ret);

// Stores the translated error in errno and returns -1L.
static inline long __jlibc_fail(long sys_ret) {
    errno = __jlibc_sys_to_errno(sys_ret);
    return -1L;
}

#endif