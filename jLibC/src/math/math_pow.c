// File: ./jLibC/src/math/math_pow.c
// ==============================================================================
// jLibC Power & Absolute-Value Functions (math.h Section 5)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements cbrt, fabs, hypot, pow, and sqrt (double, float, and
//              long double variants) per ISO C11/C17 with exact IEEE 754 edge
//              cases, overflow/underflow-safe scaling in hypot(), and full
//              exponent-parity handling in pow().
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 0. INTERNAL HELPERS
// ==============================================================================

// Returns 0 if y is not an integer, 1 if y is an odd integer, or 2 if y is an
// even integer (assumes y is finite).
static int jlibc_classify_int_f64(double y) {
    double ay = jlibc_fabs_f64(y);
    if (ay >= 0x1.0p+53) {
        return 2;  // Every binary64 integer >= 2^53 is even.
    }
    uint64_t u   = jlibc_f64_to_u64(ay);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp < 0) {
        return (ay == 0.0) ? 2 : 0;  // 0 is even; 0 < |y| < 1 is non-integer.
    }
    if (exp == 52) {
        return (u & 1ULL) ? 1 : 2;
    }

    int      frac_bits = 52 - exp;
    uint64_t frac_mask = (1ULL << frac_bits) - 1ULL;
    if ((u & frac_mask) != 0ULL) {
        return 0;  // Non-zero fractional bits.
    }
    return (u & (1ULL << frac_bits)) ? 1 : 2;
}


// ==============================================================================
// 1. ABSOLUTE VALUE (fabs)
// ==============================================================================

double fabs(double x) {
    return jlibc_fabs_f64(x);
}

float fabsf(float x) {
    return jlibc_u32_to_f32(jlibc_f32_to_u32(x) & 0x7FFFFFFFU);
}

long double fabsl(long double x) {
    if (isnan(x)) {
        return x;
    }
    return (x < 0.0L || (x == 0.0L && signbit(x))) ? -x : x;
}


// ==============================================================================
// 2. SQUARE ROOT (sqrt)
// ==============================================================================

double sqrt(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < 0.0) {
        return jlibc_domain_error(x);
    }
    if (x == 0.0 || isinf(x)) {
        return x;  // Preserves -0.0 and +inf.
    }
    return jlibc_sqrt_pos(x);
}

float sqrtf(float x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < 0.0f) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (x == 0.0f || isinf(x)) {
        return x;
    }
#if defined(__riscv) && defined(JOS_HARD_FLOAT)
    return jos_sqrtf(x);
#elif defined(__x86_64__)
    __asm__ volatile("sqrtss %0, %0" : "+x"(x));
    return x;
#elif defined(__aarch64__)
    float r;
    __asm__ volatile("fsqrt %s0, %s1" : "=w"(r) : "w"(x));
    return r;
#elif defined(__riscv) && defined(__riscv_flen) && (__riscv_flen >= 32)
    float r;
    __asm__ volatile("fsqrt.s %0, %1" : "=f"(r) : "f"(x));
    return r;
#else
    return (float)jlibc_sqrt_pos((double)x);
#endif
}

long double sqrtl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (x == 0.0L || isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)jlibc_sqrt_pos((double)x);
}


// ==============================================================================
// 3. CUBE ROOT (cbrt)
// ==============================================================================

double cbrt(double x) {
    if (isnan(x) || isinf(x) || x == 0.0) {
        return x;  // Preserves -0.0, +/-inf, and NaN.
    }

    int    neg = signbit(x);
    double ax  = jlibc_fabs_f64(x);

    // Normalize subnormals so the exponent extraction below is exact.
    int exp_bias = 0;
    if (ax < 0x1.0p-1022) {
        ax      *= 0x1.0p+54;
        exp_bias = -54;
    }

    // Divide binary exponent by 3 for an initial guess within ~5% of cbrt(ax).
    uint64_t u   = jlibc_f64_to_u64(ax);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023 + exp_bias;
    int      q   = exp / 3;
    int      rem = exp - q * 3;
    if (rem < 0) {
        rem += 3;
        q   -= 1;
    }

    // Scale mantissa into [1, 8) and use bit-hack + Newton-Raphson iterations.
    double m = jlibc_u64_to_f64((u & 0x000FFFFFFFFFFFFFULL) |
                                ((uint64_t)(1023 + rem) << 52));
    double y = jlibc_u64_to_f64((jlibc_f64_to_u64(m) / 3ULL) + 0x2A9F7893E7800000ULL);
    for (int i = 0; i < 4; ++i) {
        y = (2.0 * y + m / (y * y)) * (1.0 / 3.0);
    }

    double res = y * jlibc_u64_to_f64((uint64_t)(q + 1023) << 52);
    return neg ? -res : res;
}

float cbrtf(float x) {
    return (float)cbrt((double)x);
}

long double cbrtl(long double x) {
    if (isnan(x) || isinf(x) || x == 0.0L) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)cbrt((double)x);
}


// ==============================================================================
// 4. EUCLIDEAN HYPOTENUSE (hypot)
// ==============================================================================

double hypot(double x, double y) {
    // ISO C / IEEE 754: hypot(+/-inf, NaN) == +inf.
    if (isinf(x) || isinf(y)) {
        return INFINITY;
    }
    if (isnan(x) || isnan(y)) {
        return x + y;
    }

    double a = jlibc_fabs_f64(x);
    double b = jlibc_fabs_f64(y);
    if (a < b) {
        double t = a;
        a = b;
        b = t;
    }
    if (b == 0.0) return a;
    // A very small second term cannot affect the nearest result. Avoid
    // underflow from squaring b even when the norm itself is normal.
    if ((jlibc_f64_to_u64(a) >> 52) - (jlibc_f64_to_u64(b) >> 52) > 54)
        return a + b;

    // Rescale by a power of 2 when near overflow or underflow boundaries.
    double scale = 1.0;
    if (a > 0x1.0p+500) {
        a    *= 0x1.0p-600;
        b    *= 0x1.0p-600;
        scale = 0x1.0p+600;
    } else if (a < 0x1.0p-450) {
        a    *= 0x1.0p+600;
        b    *= 0x1.0p+600;
        scale = 0x1.0p-600;
    }

    double res = jlibc_sqrt_pos(a * a + b * b) * scale;
    if (isinf(res)) {
        errno = ERANGE;
    }
    return res;
}

float hypotf(float x, float y) {
    double r = hypot((double)x, (double)y);
    float  f = (float)r;
    if (isinf(f) && isfinite(x) && isfinite(y)) {
        errno = ERANGE;
    }
    return f;
}

long double hypotl(long double x, long double y) {
    if (isinf(x) || isinf(y)) {
        return INFINITY;
    }
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)hypot((double)x, (double)y);
}


// ==============================================================================
// 5. POWER FUNCTION (pow)
// ==============================================================================

double pow(double x, double y) {
    // ISO C11 F.10.4.4 special values for x == 1 and y == 0 (even with NaN).
    if (x == 1.0 || y == 0.0) {
        return 1.0;
    }
    if (isnan(x) || isnan(y)) {
        return x + y;
    }

    if (y == 1.0) return x;
    if (y == 2.0) {
        double square = x * x;
        if (isfinite(x) && x != 0.0 && (isinf(square) || square == 0.0))
            errno = ERANGE;
        return square;
    }
    if (y == 0.5 && x > 0.0 && isfinite(x)) return jlibc_sqrt_pos(x);

    int x_inf  = isinf(x);
    int y_inf  = isinf(y);
    int x_neg  = signbit(x);
    int y_neg  = signbit(y);
    int y_kind = y_inf ? 2 : jlibc_classify_int_f64(y);

    // Handle zero base.
    if (x == 0.0) {
        if (y_neg) {
            return jlibc_pole_error_f64((y_kind == 1) ? x : 1.0);
        }
        return (y_kind == 1) ? x : 0.0;
    }

    // Handle infinite exponent.
    if (y_inf) {
        double ax = jlibc_fabs_f64(x);
        if (ax == 1.0) {
            return 1.0;
        }
        if (ax < 1.0) {
            return y_neg ? INFINITY : 0.0;
        }
        return y_neg ? 0.0 : INFINITY;
    }

    // Handle infinite base.
    if (x_inf) {
        double sign = (x_neg && y_kind == 1) ? -1.0 : 1.0;
        if (y_neg) {
            return jlibc_copysign_f64(0.0, sign);
        }
        return jlibc_copysign_f64(INFINITY, sign);
    }

    // Finite negative base requires an integral exponent.
    double sign = 1.0;
    if (x_neg) {
        if (y_kind == 0) {
            return jlibc_domain_error(x);
        }
        if (y_kind == 1) {
            sign = -1.0;
        }
        x = -x;
    }

    double res;
    if (y_kind && jlibc_fabs_f64(y) <= 16.0) {
        // Exponentiation by squaring. Invert first so x^-n may still
        // produce a subnormal when x^n would have overflowed.
        unsigned n = (unsigned)jlibc_fabs_f64(y);
        double factor = y_neg ? 1.0 / x : x;
        res = 1.0;
        while (n) {
            if (n & 1U) res *= factor;
            n >>= 1;
            if (n) factor *= factor;
        }
    } else {
        res = exp(y * log(x));
    }
    if (isinf(res)) {
        return jlibc_range_overflow_f64(sign);
    }
    if (res == 0.0) {
        return jlibc_range_underflow_f64(sign);
    }
    return jlibc_copysign_f64(res, sign);
}

float powf(float x, float y) {
    double r = pow((double)x, (double)y);
    float  f = (float)r;
    if (isfinite(x) && isfinite(y) && x != 0.0f) {
        if (isinf(f) || f == 0.0f) {
            errno = ERANGE;
        }
    }
    return f;
}

long double powl(long double x, long double y) {
    if (x == 1.0L || y == 0.0L) {
        return 1.0L;
    }
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)pow((double)x, (double)y);
}
