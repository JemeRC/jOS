// File: ./jLibC/src/string/str_ext.c
// ==============================================================================
// jLibC Error Formatting and Heap String Duplication Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements strerror(), thread-safe strerror_r(), strdup(), and
//              strndup(). Avoids stdio dependencies so strerror() remains safe
//              to call from perror() and early user-space diagnostics.
// ==============================================================================

#include <string.h>

#include <errno.h>
#include <stdint.h>

// ==============================================================================
// 0. ERRNO MESSAGE LOOKUP & INTEGER FORMATTING
// ==============================================================================

static const char* errno_description(int errnum, int* out_known) {
    *out_known = 1;

    switch (errnum) {
        case EPERM:        return "Permission not granted";
        case ENOENT:       return "Path not found";
        case ESRCH:        return "Process not found";
        case EINTR:        return "Call interrupted";
        case EIO:          return "I/O failure";
        case ENXIO:        return "Device unavailable";
        case E2BIG:        return "Argument list too large";
        case ENOEXEC:      return "Invalid executable format";
        case EBADF:        return "Invalid file descriptor";
        case ECHILD:       return "No child process";
        case EAGAIN:       return "Resource busy, try again";
        case ENOMEM:       return "Out of memory";
        case EACCES:       return "Access denied";
        case EFAULT:       return "Invalid memory address";
        case EBUSY:        return "Resource currently busy";
        case EEXIST:       return "Entry already exists";
        case ENODEV:       return "Device does not exist";
        case ENOTDIR:      return "Not a directory";
        case EISDIR:       return "Target is a directory";
        case EINVAL:       return "Invalid argument";
        case ENFILE:       return "System open-file limit reached";
        case EMFILE:       return "Process open-file limit reached";
        case ENOTTY:       return "Not a terminal device";
        case EFBIG:        return "File size exceeds limit";
        case ENOSPC:       return "No free space remaining";
        case ESPIPE:       return "Descriptor is not seekable";
        case EROFS:        return "Filesystem is read-only";
        case EPIPE:        return "Pipe has no reader";
        case EDOM:         return "Numeric domain error";
        case ERANGE:       return "Numeric range error";
        case ENAMETOOLONG: return "Path exceeds maximum length";
        case ENOSYS:       return "Operation not implemented";
        case ENOTEMPTY:    return "Directory is not empty";
        case EOVERFLOW:    return "Value overflows destination type";
        case EILSEQ:       return "Invalid byte sequence";
        case EOPNOTSUPP:   return "Operation not supported";
        default:
            *out_known = 0;
            return NULL;
    }
}

static void format_unknown_err(char out[32], int errnum) {
    const char prefix[] = "Unknown error ";
    size_t     pos      = 0U;

    while (prefix[pos] != '\0') {
        out[pos] = prefix[pos];
        pos++;
    }

    // Unsigned negation avoids signed overflow on INT_MIN.
    unsigned int mag = (unsigned int)errnum;
    if (errnum < 0) {
        out[pos++] = '-';
        mag        = 0U - mag;
    }

    char   digits[12];
    size_t nd = 0U;
    if (mag == 0U) {
        digits[nd++] = '0';
    } else {
        while (mag > 0U) {
            digits[nd++] = (char)('0' + (mag % 10U));
            mag /= 10U;
        }
    }

    while (nd > 0U) {
        out[pos++] = digits[--nd];
    }
    out[pos] = '\0';
}


// ==============================================================================
// 1. ERROR STRING FUNCTIONS
// ==============================================================================

char* strerror(int errnum) {
    static char g_unknown_buf[32];

    int         known = 0;
    const char* msg   = errno_description(errnum, &known);
    if (!known) {
        format_unknown_err(g_unknown_buf, errnum);
        return g_unknown_buf;
    }
    return (char*)(uintptr_t)msg;
}

int strerror_r(int errnum, char* buf, size_t buflen) {
    if (buf == NULL) {
        return EINVAL;
    }

    int         known = 0;
    char        tmp[32];
    const char* msg = errno_description(errnum, &known);
    if (!known) {
        format_unknown_err(tmp, errnum);
        msg = tmp;
    }

    if (buflen == 0U) {
        return ERANGE;
    }

    size_t len      = strlen(msg);
    size_t copy_len = (len < buflen) ? len : (buflen - 1U);
    if (copy_len > 0U) {
        memcpy(buf, msg, copy_len);
    }
    buf[copy_len] = '\0';

    if (len >= buflen) {
        return ERANGE;
    }
    return known ? 0 : EINVAL;
}