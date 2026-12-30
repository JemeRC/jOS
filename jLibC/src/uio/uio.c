// File: ./jLibC/src/uio/uio.c
// ==============================================================================
// jLibC Scatter/Gather I/O Implementation
// ==============================================================================

#include <sys/uio.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define UIO_STACK_BUF_SIZE 512U

static int validate_iov(const struct iovec* iov, int iovcnt, size_t* out_total) {
    if (iovcnt < 0 || iovcnt > UIO_MAXIOV) {
        errno = EINVAL;
        return -1;
    }
    if (iovcnt == 0) {
        *out_total = 0U;
        return 0;
    }
    if (iov == NULL) {
        errno = EFAULT;
        return -1;
    }

    size_t total = 0U;
    for (int i = 0; i < iovcnt; i++) {
        if (iov[i].iov_len > (size_t)INT64_MAX - total) {
            errno = EINVAL;
            return -1;
        }
        if (iov[i].iov_len > 0U && iov[i].iov_base == NULL) {
            errno = EFAULT;
            return -1;
        }
        total += iov[i].iov_len;
    }

    *out_total = total;
    return 0;
}

ssize_t readv(int fd, const struct iovec* iov, int iovcnt) {
    size_t total = 0U;
    if (validate_iov(iov, iovcnt, &total) != 0) {
        return -1;
    }
    if (total == 0U) {
        return 0;
    }

    if (total <= UIO_STACK_BUF_SIZE) {
        unsigned char buf[UIO_STACK_BUF_SIZE];
        ssize_t n = read(fd, buf, total);
        if (n <= 0) {
            return n;
        }
        size_t rem = (size_t)n;
        size_t off = 0U;
        for (int i = 0; i < iovcnt && rem > 0U; i++) {
            size_t chunk = (iov[i].iov_len < rem) ? iov[i].iov_len : rem;
            if (chunk > 0U) {
                memcpy(iov[i].iov_base, buf + off, chunk);
                off += chunk;
                rem -= chunk;
            }
        }
        return n;
    }

    int saved_errno = errno;
    ssize_t total_read = 0;
    for (int i = 0; i < iovcnt; i++) {
        if (iov[i].iov_len == 0U) {
            continue;
        }
        ssize_t n = read(fd, iov[i].iov_base, iov[i].iov_len);
        if (n < 0) {
            if (total_read > 0) {
                errno = saved_errno;
                return total_read;
            }
            return -1;
        }
        total_read += n;
        if ((size_t)n < iov[i].iov_len) {
            break;
        }
    }
    return total_read;
}

ssize_t writev(int fd, const struct iovec* iov, int iovcnt) {
    size_t total = 0U;
    if (validate_iov(iov, iovcnt, &total) != 0) {
        return -1;
    }
    if (total == 0U) {
        return 0;
    }

    if (total <= UIO_STACK_BUF_SIZE) {
        unsigned char buf[UIO_STACK_BUF_SIZE];
        size_t off = 0U;
        for (int i = 0; i < iovcnt; i++) {
            if (iov[i].iov_len > 0U) {
                memcpy(buf + off, iov[i].iov_base, iov[i].iov_len);
                off += iov[i].iov_len;
            }
        }
        return write(fd, buf, total);
    }

    int saved_errno = errno;
    ssize_t total_written = 0;
    for (int i = 0; i < iovcnt; i++) {
        if (iov[i].iov_len == 0U) {
            continue;
        }
        ssize_t n = write(fd, iov[i].iov_base, iov[i].iov_len);
        if (n < 0) {
            if (total_written > 0) {
                errno = saved_errno;
                return total_written;
            }
            return -1;
        }
        total_written += n;
        if ((size_t)n < iov[i].iov_len) {
            break;
        }
    }
    return total_written;
}