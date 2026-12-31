// File: ./jLibC/src/math/math_round.c
// ==============================================================================
// jLibC Nearest-Integer & Rounding Functions (math.h Section 7)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements ceil, floor, nearbyint, rint, lrint, llrint, round,
//              lround, llround, and trunc (double, float, and long double
//              variants) per ISO C11/C17 using IEEE 754 bit manipulation and
//              the classic 2^52 / 2^23 rounding-magic technique for rint().
// ==============================================================================

#include <limits.h>
#include "math_internal.h"

// ==============================================================================
// 0. INTERNAL BIT-CASTING & HELPERS
// ==============================================================================

// Computes rint(x) for binary64 using the active IEEE 754 rounding mode.
static double jlibc_rint_f64(double x) {
    const double two52 = 0x1.0p+52;
    uint64_t u   = jlibc_f64_to_u64(x);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp >= 52) {
        return x;  // Already integral, infinite, or NaN.
    }
    int    neg = (u >> 63) != 0;
    double y   = neg ? ((x - two52) + two52) : ((x + two52) - two52);
    if (y == 0.0) {
        return neg ? -0.0 : 0.0;  // Preserve sign of zero.
    }
    return y;
}

// Computes rintf(x) for binary32 using the active IEEE 754 rounding mode.
static float jlibc_rint_f32(float x) {
    const float two23 = 0x1.0p+23f;
    uint32_t u   = jlibc_f32_to_u32(x);
    int      exp = (int)((u >> 23) & 0xFFU) - 127;
    if (exp >= 23) {
        return x;
    }
    int   neg = (u >> 31) != 0;
    float y   = neg ? ((x - two23) + two23) : ((x + two23) - two23);
    if (y == 0.0f) {
        return neg ? -0.0f : 0.0f;
    }
    return y;
}


// ==============================================================================
// 1. TRUNCATE (trunc)
// ==============================================================================

double trunc(double x) {
    uint64_t u   = jlibc_f64_to_u64(x);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp >= 52) {
        return x;  // Integral, infinite, or NaN.
    }
    if (exp < 0) {
        return jlibc_u64_to_f64(u & 0x8000000000000000ULL);  // Signed zero.
    }
    uint64_t mask = ~((1ULL << (52 - exp)) - 1ULL);
    return jlibc_u64_to_f64(u & mask);
}

float truncf(float x) {
    uint32_t u   = jlibc_f32_to_u32(x);
    int      exp = (int)((u >> 23) & 0xFFU) - 127;
    if (exp >= 23) {
        return x;
    }
    if (exp < 0) {
        return jlibc_u32_to_f32(u & 0x80000000U);
    }
    uint32_t mask = ~((1U << (23 - exp)) - 1U);
    return jlibc_u32_to_f32(u & mask);
}

long double truncl(long double x) {
    return (long double)trunc((double)x);
}


// ==============================================================================
// 2. FLOOR & CEIL (floor, ceil)
// ==============================================================================

double floor(double x) {
    uint64_t u   = jlibc_f64_to_u64(x);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp >= 52) {
        return x;  // Integral, infinite, or NaN.
    }
    int neg = (u >> 63) != 0;
    if (exp < 0) {
        if ((u & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) {
            return x;  // Preserve +/-0.0.
        }
        return neg ? -1.0 : 0.0;
    }
    uint64_t frac_mask = (1ULL << (52 - exp)) - 1ULL;
    if ((u & frac_mask) == 0ULL) {
        return x;  // Already an integer.
    }
    double t = jlibc_u64_to_f64(u & ~frac_mask);
    return neg ? (t - 1.0) : t;
}

float floorf(float x) {
    uint32_t u   = jlibc_f32_to_u32(x);
    int      exp = (int)((u >> 23) & 0xFFU) - 127;
    if (exp >= 23) {
        return x;
    }
    int neg = (u >> 31) != 0;
    if (exp < 0) {
        if ((u & 0x7FFFFFFFU) == 0U) {
            return x;
        }
        return neg ? -1.0f : 0.0f;
    }
    uint32_t frac_mask = (1U << (23 - exp)) - 1U;
    if ((u & frac_mask) == 0U) {
        return x;
    }
    float t = jlibc_u32_to_f32(u & ~frac_mask);
    return neg ? (t - 1.0f) : t;
}

long double floorl(long double x) {
    return (long double)floor((double)x);
}

double ceil(double x) {
    uint64_t u   = jlibc_f64_to_u64(x);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp >= 52) {
        return x;  // Integral, infinite, or NaN.
    }
    int neg = (u >> 63) != 0;
    if (exp < 0) {
        if ((u & 0x7FFFFFFFFFFFFFFFULL) == 0ULL) {
            return x;  // Preserve +/-0.0.
        }
        return neg ? -0.0 : 1.0;
    }
    uint64_t frac_mask = (1ULL << (52 - exp)) - 1ULL;
    if ((u & frac_mask) == 0ULL) {
        return x;  // Already an integer.
    }
    double t = jlibc_u64_to_f64(u & ~frac_mask);
    return neg ? t : (t + 1.0);
}

float ceilf(float x) {
    uint32_t u   = jlibc_f32_to_u32(x);
    int      exp = (int)((u >> 23) & 0xFFU) - 127;
    if (exp >= 23) {
        return x;
    }
    int neg = (u >> 31) != 0;
    if (exp < 0) {
        if ((u & 0x7FFFFFFFU) == 0U) {
            return x;
        }
        return neg ? -0.0f : 1.0f;
    }
    uint32_t frac_mask = (1U << (23 - exp)) - 1U;
    if ((u & frac_mask) == 0U) {
        return x;
    }
    float t = jlibc_u32_to_f32(u & ~frac_mask);
    return neg ? t : (t + 1.0f);
}

long double ceill(long double x) {
    return (long double)ceil((double)x);
}


// ==============================================================================
// 3. RINT & NEARBYINT (rint, nearbyint, lrint, llrint)
// ==============================================================================

double rint(double x) {
    return jlibc_rint_f64(x);
}

float rintf(float x) {
    return jlibc_rint_f32(x);
}

long double rintl(long double x) {
    return (long double)jlibc_rint_f64((double)x);
}

double nearbyint(double x) {
    // Without fenv.h save/restore, delegates to rint() (matches result).
    return jlibc_rint_f64(x);
}

float nearbyintf(float x) {
    return jlibc_rint_f32(x);
}

long double nearbyintl(long double x) {
    return (long double)jlibc_rint_f64((double)x);
}

long int lrint(double x) {
    double r = jlibc_rint_f64(x);
    if (!isfinite(r) || r < (double)LONG_MIN || r >= -(double)LONG_MIN) {
        errno = EDOM;
        return 0L;
    }
    return (long int)r;
}

long int lrintf(float x) {
    return lrint((double)x);
}

long int lrintl(long double x) {
    return lrint((double)x);
}

long long int llrint(double x) {
    double r = jlibc_rint_f64(x);
    if (!isfinite(r) || r < (double)LLONG_MIN || r >= -(double)LLONG_MIN) {
        errno = EDOM;
        return 0LL;
    }
    return (long long int)r;
}

long long int llrintf(float x) {
    return llrint((double)x);
}

long long int llrintl(long double x) {
    return llrint((double)x);
}


// ==============================================================================
// 4. ROUND HALF AWAY FROM ZERO (round, lround, llround)
// ==============================================================================

// Add half an integer unit directly to the magnitude bits, then clear the
// fraction. This avoids rounding the predecessor of 0.5 up to a false tie.
double round(double x) {
    uint64_t bits = jlibc_f64_to_u64(x);
    unsigned e = (unsigned)(bits >> 52) & 0x7ffU;
    if (e >= 1023 + 52) return x;
    if (e < 1023) return jlibc_copysign_f64(e == 1022 ? 1.0 : 0.0, x);
    uint64_t unit = 1ULL << (1023 + 52 - e);
    return jlibc_u64_to_f64((bits + (unit >> 1)) & ~(unit - 1));
}

float roundf(float x) {
    uint32_t bits = jlibc_f32_to_u32(x);
    unsigned e = (bits >> 23) & 0xffU;
    if (e >= 127 + 23) return x;
    if (e < 127) return jlibc_copysign_f32(e == 126 ? 1.0f : 0.0f, x);
    uint32_t unit = 1U << (127 + 23 - e);
    return jlibc_u32_to_f32((bits + (unit >> 1)) & ~(unit - 1));
}

long double roundl(long double x) {
    return (long double)round((double)x);
}

long int lround(double x) {
    double r = round(x);
    if (!isfinite(r) || r < (double)LONG_MIN || r >= -(double)LONG_MIN) {
        errno = EDOM;
        return 0L;
    }
    return (long int)r;
}

long int lroundf(float x) {
    return lround((double)x);
}

long int lroundl(long double x) {
    return lround((double)x);
}

long long int llround(double x) {
    double r = round(x);
    if (!isfinite(r) || r < (double)LLONG_MIN || r >= -(double)LLONG_MIN) {
        errno = EDOM;
        return 0LL;
    }
    return (long long int)r;
}

long long int llroundf(float x) {
    return llround((double)x);
}

long long int llroundl(long double x) {
    return llround((double)x);
}
