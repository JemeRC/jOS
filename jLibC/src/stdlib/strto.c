// File: ./jLibC/src/stdlib/strto.c
// ==============================================================================
// jLibC Numeric String Conversions Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements strtol/strtoul/strtoll/strtoull and atoi/atol/atoll
//              with strict ISO C overflow and endptr semantics. Floating-point
//              conversions are stubbed (ENOSYS) until user-space FPU/SSE/NEON
//              context switching is guaranteed by the kernel.
// ==============================================================================

#include <stdlib.h>
#include <inttypes.h>

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>

// ==============================================================================
// 0. SHARED INTEGER PARSING CORE
// ==============================================================================

static int digit_value(int ch, int base) {
    int val = -1;
    if (ch >= '0' && ch <= '9') {
        val = ch - '0';
    } else if (ch >= 'a' && ch <= 'z') {
        val = ch - 'a' + 10;
    } else if (ch >= 'A' && ch <= 'Z') {
        val = ch - 'A' + 10;
    }
    return (val >= 0 && val < base) ? val : -1;
}

#define CHAR_TYPE char
#define PARSE_UINT parse_uint_core
#include "parse_uint.inc"

#define CHAR_TYPE wchar_t
#define PARSE_UINT parse_wide_core
#include "parse_uint.inc"

// ==============================================================================
// 1. INTEGER CONVERSIONS
// ==============================================================================

long strtol(const char* restrict nptr, char** restrict endptr, int base) {
    unsigned long long max_pos = (unsigned long long)LONG_MAX;
    unsigned long long max_neg = (unsigned long long)LONG_MAX + 1ULL;
    int neg = 0, overflow = 0, any = 0;

    unsigned long long acc = parse_uint_core(nptr, endptr, base, max_pos,
                                             max_neg, &neg, &overflow, &any);
    if (!any) {
        return 0L;
    }
    if (overflow) {
        errno = ERANGE;
        return neg ? LONG_MIN : LONG_MAX;
    }
    if (neg) {
        return (acc == max_neg) ? LONG_MIN : -(long)acc;
    }
    return (long)acc;
}

long long strtoll(const char* restrict nptr, char** restrict endptr, int base) {
    unsigned long long max_pos = (unsigned long long)LLONG_MAX;
    unsigned long long max_neg = (unsigned long long)LLONG_MAX + 1ULL;
    int neg = 0, overflow = 0, any = 0;

    unsigned long long acc = parse_uint_core(nptr, endptr, base, max_pos,
                                             max_neg, &neg, &overflow, &any);
    if (!any) {
        return 0LL;
    }
    if (overflow) {
        errno = ERANGE;
        return neg ? LLONG_MIN : LLONG_MAX;
    }
    if (neg) {
        return (acc == max_neg) ? LLONG_MIN : -(long long)acc;
    }
    return (long long)acc;
}

unsigned long strtoul(const char* restrict nptr, char** restrict endptr,
                      int base) {
    unsigned long long limit = (unsigned long long)ULONG_MAX;
    int neg = 0, overflow = 0, any = 0;

    unsigned long long acc = parse_uint_core(nptr, endptr, base, limit, limit,
                                             &neg, &overflow, &any);
    if (!any) {
        return 0UL;
    }
    if (overflow) {
        errno = ERANGE;
        return ULONG_MAX;
    }
    return neg ? (0UL - (unsigned long)acc) : (unsigned long)acc;
}

unsigned long long strtoull(const char* restrict nptr, char** restrict endptr,
                            int base) {
    unsigned long long limit = ULLONG_MAX;
    int neg = 0, overflow = 0, any = 0;

    unsigned long long acc = parse_uint_core(nptr, endptr, base, limit, limit,
                                             &neg, &overflow, &any);
    if (!any) {
        return 0ULL;
    }
    if (overflow) {
        errno = ERANGE;
        return ULLONG_MAX;
    }
    return neg ? (0ULL - acc) : acc;
}

int atoi(const char* nptr) {
    return (int)strtol(nptr, NULL, 10);
}

long atol(const char* nptr) {
    return strtol(nptr, NULL, 10);
}

long long atoll(const char* nptr) {
    return strtoll(nptr, NULL, 10);
}


// ==============================================================================
// 2. FLOATING-POINT CONVERSIONS (DEFERRED)
// ==============================================================================
// Guarded behind JLIBC_ENABLE_FLOAT because x86_64 (-mno-sse) and AArch64
// (-mgeneral-regs-only) reject FP return types at the ABI level until
// user-space FPU/SSE/NEON context switching is enabled.

#ifdef JLIBC_ENABLE_FLOAT

double strtod(const char* restrict nptr, char** restrict endptr) {
    if (endptr != NULL) {
        *endptr = (char*)(uintptr_t)nptr;
    }
    errno = ENOSYS;
    return 0.0;
}

float strtof(const char* restrict nptr, char** restrict endptr) {
    if (endptr != NULL) {
        *endptr = (char*)(uintptr_t)nptr;
    }
    errno = ENOSYS;
    return 0.0f;
}

long double strtold(const char* restrict nptr, char** restrict endptr) {
    if (endptr != NULL) {
        *endptr = (char*)(uintptr_t)nptr;
    }
    errno = ENOSYS;
    return 0.0L;
}

double atof(const char* nptr) {
    return strtod(nptr, NULL);
}

#endif // JLIBC_ENABLE_FLOAT

// jOS targets use 64-bit intmax_t and long long.
_Static_assert(INTMAX_MAX == LLONG_MAX && UINTMAX_MAX == ULLONG_MAX,
               "intmax_t must match the long long conversion range");

intmax_t imaxabs(intmax_t value) {
    return value < 0 ? -value : value;
}

imaxdiv_t imaxdiv(intmax_t numer, intmax_t denom) {
    return (imaxdiv_t){ numer / denom, numer % denom };
}

intmax_t strtoimax(const char* s, char** end, int base) {
    return strtoll(s, end, base);
}

uintmax_t strtoumax(const char* s, char** end, int base) {
    return strtoull(s, end, base);
}

intmax_t wcstoimax(const wchar_t* s, wchar_t** end, int base) {
    int neg, overflow, any;
    const uintmax_t limit = (uintmax_t)INTMAX_MAX + 1U;
    uintmax_t n = parse_wide_core(s, end, base, INTMAX_MAX, limit, &neg, &overflow, &any);
    if (!any) return 0;
    if (overflow) {
        errno = ERANGE;
        return neg ? INTMAX_MIN : INTMAX_MAX;
    }
    if (!neg) return (intmax_t)n;
    return n == limit ? INTMAX_MIN : -(intmax_t)n;
}

uintmax_t wcstoumax(const wchar_t* s, wchar_t** end, int base) {
    int neg, overflow, any;
    uintmax_t n = parse_wide_core(s, end, base, UINTMAX_MAX, UINTMAX_MAX,
                                 &neg, &overflow, &any);
    if (!any) return 0;
    if (overflow) {
        errno = ERANGE;
        return UINTMAX_MAX;
    }
    return neg ? 0U - n : n;
}
