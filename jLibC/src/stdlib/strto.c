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

static unsigned long long parse_uint_core(const char* nptr, char** endptr,
                                          int base,
                                          unsigned long long max_pos,
                                          unsigned long long max_neg,
                                          int* out_neg, int* out_overflow,
                                          int* out_any) {
    *out_neg      = 0;
    *out_overflow = 0;
    *out_any      = 0;

    if (nptr == NULL) {
        if (endptr != NULL) {
            *endptr = NULL;
        }
        return 0ULL;
    }

    if (base != 0 && (base < 2 || base > 36)) {
        errno = EINVAL;
        if (endptr != NULL) {
            *endptr = (char*)(uintptr_t)nptr;
        }
        return 0ULL;
    }

    const char* p = nptr;
    while (isspace((unsigned char)*p)) {
        p++;
    }

    int neg = 0;
    if (*p == '+') {
        p++;
    } else if (*p == '-') {
        neg = 1;
        p++;
    }

    // Handle optional "0x"/"0X" and leading "0" prefixes according to base.
    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X') && digit_value((unsigned char)p[2], 16) >= 0) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }

    unsigned long long ubase    = (unsigned long long)base;
    unsigned long long limit    = neg ? max_neg : max_pos;
    unsigned long long cutoff   = limit / ubase;
    unsigned long long cutlim   = limit % ubase;
    unsigned long long acc      = 0ULL;
    int                any      = 0;
    int                overflow = 0;

    for (;;) {
        int d = digit_value((unsigned char)*p, base);
        if (d < 0) {
            break;
        }
        any = 1;
        if (overflow || acc > cutoff ||
            (acc == cutoff && (unsigned long long)d > cutlim)) {
            overflow = 1;
        } else {
            acc = (acc * ubase) + (unsigned long long)d;
        }
        p++;
    }

    if (endptr != NULL) {
        *endptr = (char*)(uintptr_t)(any ? p : nptr);
    }

    *out_neg      = neg;
    *out_overflow = overflow;
    *out_any      = any;
    return acc;
}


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