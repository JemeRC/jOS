// File: ./jLibC/src/err/err.c
// ==============================================================================
// jLibC BSD err/warn Helpers Implementation
// ==============================================================================

#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void emit_diag(int include_errno, int saved_errno,
                      const char* fmt, va_list ap) {
    if (fmt != NULL) {
        vfprintf(stderr, fmt, ap);
        if (include_errno) {
            fputs(": ", stderr);
        }
    }
    if (include_errno) {
        fputs(strerror(saved_errno), stderr);
    }
    fputc('\n', stderr);
}

void vwarn(const char* fmt, va_list ap) {
    int saved = errno;
    emit_diag(1, saved, fmt, ap);
    errno = saved;
}

void warn(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vwarn(fmt, ap);
    va_end(ap);
}

void vwarnx(const char* fmt, va_list ap) {
    int saved = errno;
    emit_diag(0, 0, fmt, ap);
    errno = saved;
}

void warnx(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vwarnx(fmt, ap);
    va_end(ap);
}

_JLIBC_ERR_NORETURN void verr(int status, const char* fmt, va_list ap) {
    int saved = errno;
    emit_diag(1, saved, fmt, ap);
    exit(status);
}

_JLIBC_ERR_NORETURN void err(int status, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    verr(status, fmt, ap);
}

_JLIBC_ERR_NORETURN void verrx(int status, const char* fmt, va_list ap) {
    emit_diag(0, 0, fmt, ap);
    exit(status);
}

_JLIBC_ERR_NORETURN void errx(int status, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    verrx(status, fmt, ap);
}
