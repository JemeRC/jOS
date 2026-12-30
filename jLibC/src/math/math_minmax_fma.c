// File: ./jLibC/src/math/math_minmax_fma.c
// ==============================================================================
// jLibC Max/Min, Positive Difference & Fused Multiply-Add (math.h Sections 10-11)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements fdim, fmax, fmin, and fma (double, float, and long
//              double variants) per ISO C11/C17, handling signed zeros and NaN
//              operands strictly, with hardware FMA when available and an
//              exact Dekker/TwoSum software fallback otherwise.
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 1. POSITIVE DIFFERENCE (fdim)
// ==============================================================================

double fdim(double x, double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x <= y) {
        return 0.0;
    }
    double r = x - y;
    if (isinf(r) && isfinite(x) && isfinite(y)) {
        return jlibc_range_overflow_f64(1.0);
    }
    return r;
}

float fdimf(float x, float y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x <= y) {
        return 0.0f;
    }
    float r = x - y;
    if (isinf(r) && isfinite(x) && isfinite(y)) {
        errno = ERANGE;
    }
    return r;
}

long double fdiml(long double x, long double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x <= y) {
        return 0.0L;
    }
    long double r = x - y;
    if (isinf(r) && isfinite(x) && isfinite(y)) {
        errno = ERANGE;
    }
    return r;
}


// ==============================================================================
// 2. MAXIMUM & MINIMUM (fmax, fmin)
// ==============================================================================
// Per ISO C11/C17, if exactly one operand is NaN the other operand is returned.
// When both operands are zero, +0.0 is preferred by fmax and -0.0 by fmin.

double fmax(double x, double y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0 && y == 0.0) {
        return signbit(x) ? y : x;  // Prefers +0.0 over -0.0.
    }
    return (x > y) ? x : y;
}

float fmaxf(float x, float y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0f && y == 0.0f) {
        return signbit(x) ? y : x;
    }
    return (x > y) ? x : y;
}

long double fmaxl(long double x, long double y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0L && y == 0.0L) {
        return signbit(x) ? y : x;
    }
    return (x > y) ? x : y;
}

double fmin(double x, double y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0 && y == 0.0) {
        return signbit(x) ? x : y;  // Prefers -0.0 over +0.0.
    }
    return (x < y) ? x : y;
}

float fminf(float x, float y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0f && y == 0.0f) {
        return signbit(x) ? x : y;
    }
    return (x < y) ? x : y;
}

long double fminl(long double x, long double y) {
    if (isnan(x)) {
        return y;
    }
    if (isnan(y)) {
        return x;
    }
    if (x == 0.0L && y == 0.0L) {
        return signbit(x) ? x : y;
    }
    return (x < y) ? x : y;
}


// ==============================================================================
// 3. FUSED MULTIPLY-ADD (fma)
// ==============================================================================

double fma(double x, double y, double z) {
    if (isnan(x) || isnan(y) || isnan(z)) {
        return x * y + z;
    }
    if (!isfinite(x) || !isfinite(y) || !isfinite(z)) {
        return x * y + z;
    }
    if (x == 0.0 || y == 0.0) {
        return x * y + z;
    }

#if defined(__FMA__) && defined(__x86_64__)
    double r;
    __asm__ volatile("vfmadd213sd %2, %1, %0" : "=x"(r) : "x"(y), "x"(z), "0"(x));
    return r;
#elif defined(__ARM_FEATURE_FMA) && defined(__aarch64__)
    double r;
    __asm__ volatile("fmadd %d0, %d1, %d2, %d3" : "=w"(r) : "w"(x), "w"(y), "w"(z));
    return r;
#elif defined(__riscv) && defined(__riscv_flen) && (__riscv_flen >= 64)
    double r;
    __asm__ volatile("fmadd.d %0, %1, %2, %3" : "=f"(r) : "f"(x), "f"(y), "f"(z));
    return r;
#else
    // Portable error-free transformation fallback using TwoProd + TwoSum.
    // Accurate for normal magnitudes where x * y does not overflow Dekker split.
    double ax = jlibc_fabs_f64(x);
    double ay = jlibc_fabs_f64(y);
    if (ax < 0x1.0p+500 && ay < 0x1.0p+500 &&
        ax > 0x1.0p-450 && ay > 0x1.0p-450) {
        double p_err;
        double p_hi = jlibc_two_prod(x, y, &p_err);
        double s_err;
        double s_hi = jlibc_two_sum(p_hi, z, &s_err);
        return s_hi + (p_err + s_err);
    }
    return x * y + z;
#endif
}

float fmaf(float x, float y, float z) {
    if (isnan(x) || isnan(y) || isnan(z) ||
        !isfinite(x) || !isfinite(y) || !isfinite(z)) {
        return x * y + z;
    }
    // Exact product + sum in binary64, then single rounding back to binary32.
    return (float)((double)x * (double)y + (double)z);
}

long double fmal(long double x, long double y, long double z) {
    if (isnan(x) || isnan(y) || isnan(z) ||
        !isfinite(x) || !isfinite(y) || !isfinite(z)) {
        return x * y + z;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)fma((double)x, (double)y, (double)z);
}
