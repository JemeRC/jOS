// File: ./jLibC/include/sys/uio.h
// ==============================================================================
// jLibC Scatter/Gather I/O Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares struct iovec, UIO_MAXIOV, readv(), and writev().
// ==============================================================================

#ifndef JOS_JLIBC_SYS_UIO_H
#define JOS_JLIBC_SYS_UIO_H

#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef UIO_MAXIOV
#define UIO_MAXIOV 1024
#endif

// Describes a contiguous memory region for scatter/gather I/O.
struct iovec {
    void*  iov_base;
    size_t iov_len;
};

// Reads data from fd into the iovcnt buffers described by iov.
ssize_t readv(int fd, const struct iovec* iov, int iovcnt);

// Writes data from the iovcnt buffers described by iov to fd.
ssize_t writev(int fd, const struct iovec* iov, int iovcnt);

#ifdef __cplusplus
}
#endif

#endif