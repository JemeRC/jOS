// File: ./jLibC/src/math/math_rem.c
// ==============================================================================
// jLibC Remainder Functions Implementation (math.h Section 8)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements fmod, remainder, and remquo (double, float, and
//              long double variants) per ISO C11/C17 using exact binary
//              shift-and-subtract reduction so no precision is lost even when
//              |x| >> |y|.
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 0. INTERNAL BIT-CASTING & EXACT REDUCTION HELPERS
// ==============================================================================

// Computes exact |x| mod |y| for finite |x| >= |y| > 0, optionally tracking
// the lowest 3 bits of the integer quotient in *q_lo (if non-NULL).
static double jlibc_fmod_core_f64(double ax, double ay, uint32_t* q_lo) {
    uint64_t ux = jlibc_f64_to_u64(ax);
    uint64_t uy = jlibc_f64_to_u64(ay);
    int      ex = (int)((ux >> 52) & 0x7FFU);
    int      ey = (int)((uy >> 52) & 0x7FFU);
    uint64_t mx = ux & 0x000FFFFFFFFFFFFFULL;
    uint64_t my = uy & 0x000FFFFFFFFFFFFFULL;

    // Normalize x if subnormal.
    if (ex == 0) {
        ex = 1;  // Subnormals share the minimum normal exponent.
        while ((mx & (1ULL << 52)) == 0ULL) {
            mx <<= 1;
            --ex;
        }
        mx &= 0x000FFFFFFFFFFFFFULL;
    }
    // Normalize y if subnormal.
    if (ey == 0) {
        ey = 1;  // Subnormals share the minimum normal exponent.
        while ((my & (1ULL << 52)) == 0ULL) {
            my <<= 1;
            --ey;
        }
        my &= 0x000FFFFFFFFFFFFFULL;
    }

    mx |= (1ULL << 52);
    my |= (1ULL << 52);

    uint32_t q = 0U;
    for (; ex > ey; --ex) {
        q <<= 1;
        if (mx >= my) {
            mx -= my;
            q |= 1U;
        }
        mx <<= 1;
    }
    q <<= 1;
    if (mx >= my) {
        mx -= my;
        q |= 1U;
    }

    if (q_lo != 0) {
        *q_lo = q & 7U;
    }
    if (mx == 0ULL) {
        return 0.0;
    }

    // Re-normalize remainder into IEEE 754 binary64 (normal or subnormal).
    while ((mx & (1ULL << 52)) == 0ULL) {
        mx <<= 1;
        --ex;
    }
    if (ex > 0) {
        return jlibc_u64_to_f64(((uint64_t)ex << 52) |
                                (mx & 0x000FFFFFFFFFFFFFULL));
    }
    // Subnormal result: shift mantissa right by (1 - ex).
    int shift = 1 - ex;
    mx = (shift >= 64) ? 0ULL : (mx >> shift);
    return jlibc_u64_to_f64(mx);
}


// ==============================================================================
// 1. FLOATING-POINT REMAINDER TRUNCATED TOWARD ZERO (fmod)
// ==============================================================================

double fmod(double x, double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0) {
        return jlibc_domain_error(x);
    }
    if (isinf(y)) {
        return x;  // Preserves sign of x (including -0.0).
    }

    double ax = jlibc_fabs_f64(x);
    double ay = jlibc_fabs_f64(y);
    if (ax < ay) {
        return x;
    }
    if (ax == ay) {
        return jlibc_copysign_f64(0.0, x);
    }

    double r = jlibc_fmod_core_f64(ax, ay, 0);
    return jlibc_copysign_f64(r, x);
}

float fmodf(float x, float y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0f) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(y)) {
        return x;
    }
    return (float)fmod((double)x, (double)y);
}

long double fmodl(long double x, long double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(y)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)fmod((double)x, (double)y);
}


// ==============================================================================
// 2. IEEE 754 REMAINDER & QUOTIENT (remquo, remainder)
// ==============================================================================

double remquo(double x, double y, int* quo) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0) {
        return jlibc_domain_error(x);
    }
    if (isinf(y)) {
        if (quo != 0) {
            *quo = 0;
        }
        return x;
    }

    int    sx = signbit(x);
    int    sy = signbit(y);
    double ax = jlibc_fabs_f64(x);
    double ay = jlibc_fabs_f64(y);

    uint32_t q = 0U;
    double   r = (ax < ay) ? ax : jlibc_fmod_core_f64(ax, ay, &q);

    // Adjust from truncated remainder [0, ay) to nearest-even remainder
    // in [-ay/2, +ay/2].
    // Avoid rounding half an odd subnormal divisor.
    double complement = ay - r;
    if (r > complement || (r == complement && (q & 1U) != 0U)) {
        r -= ay;
        q = (q + 1U) & 7U;
    }

    if (quo != 0) {
        int q_signed = (int)q;
        *quo = (sx != sy) ? -q_signed : q_signed;
    }
    if (r == 0.0) {
        return sx ? -0.0 : 0.0;
    }
    return sx ? -r : r;
}

float remquof(float x, float y, int* quo) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0f) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(y)) {
        if (quo != 0) {
            *quo = 0;
        }
        return x;
    }
    return (float)remquo((double)x, (double)y, quo);
}

long double remquol(long double x, long double y, int* quo) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (isinf(x) || y == 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(y)) {
        if (quo != 0) {
            *quo = 0;
        }
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)remquo((double)x, (double)y, quo);
}

double remainder(double x, double y) {
    return remquo(x, y, 0);
}

float remainderf(float x, float y) {
    return remquof(x, y, 0);
}

long double remainderl(long double x, long double y) {
    return remquol(x, y, 0);
}
