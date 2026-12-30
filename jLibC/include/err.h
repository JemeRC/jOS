// File: ./jLibC/include/err.h
// ==============================================================================
// jLibC Diagnostic Exit and Warning Helpers
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares warn/err family utilities writing formatted diagnostics
//              (with optional strerror(errno) suffix) to stderr.
// ==============================================================================

#ifndef JOS_JLIBC_ERR_H
#define JOS_JLIBC_ERR_H

#include <stdarg.h>

#if defined(__cplusplus) && __cplusplus >= 201103L
    #define _JLIBC_ERR_NORETURN [[noreturn]]
#elif defined(__GNUC__) || defined(__clang__)
    #define _JLIBC_ERR_NORETURN __attribute__((__noreturn__))
#else
    #define _JLIBC_ERR_NORETURN _Noreturn
#endif

#if defined(__GNUC__) || defined(__clang__)
    #define _JLIBC_ERR_FMT(f, a) __attribute__((__format__(__printf__, f, a)))
#else
    #define _JLIBC_ERR_FMT(f, a)
#endif

#ifdef __cplusplus
extern "C" {
#endif

void warn(const char* fmt, ...) _JLIBC_ERR_FMT(1, 2);
void vwarn(const char* fmt, va_list ap) _JLIBC_ERR_FMT(1, 0);
void warnx(const char* fmt, ...) _JLIBC_ERR_FMT(1, 2);
void vwarnx(const char* fmt, va_list ap) _JLIBC_ERR_FMT(1, 0);

_JLIBC_ERR_NORETURN void err(int status, const char* fmt, ...) _JLIBC_ERR_FMT(2, 3);
_JLIBC_ERR_NORETURN void verr(int status, const char* fmt, va_list ap) _JLIBC_ERR_FMT(2, 0);
_JLIBC_ERR_NORETURN void errx(int status, const char* fmt, ...) _JLIBC_ERR_FMT(2, 3);
_JLIBC_ERR_NORETURN void verrx(int status, const char* fmt, va_list ap) _JLIBC_ERR_FMT(2, 0);

#ifdef __cplusplus
}
#endif

#endif