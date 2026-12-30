// File: ./jLibC/src/math/math_internal.h
// ==============================================================================
// jLibC Internal Mathematics Helpers
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Private IEEE 754 bit-manipulation helpers, exact split pi and
//              ln(2) constants, range/pole/domain error helpers, scaling,
//              error-free transformations (TwoSum/TwoProd), shared Taylor/series
//              kernels, and hard-float/software sqrt(x) used across src/math/
//              modules under -ffreestanding -fno-builtin.
// ==============================================================================

#ifndef JOS_JLIBC_MATH_INTERNAL_H
#define JOS_JLIBC_MATH_INTERNAL_H

#include <errno.h>
#include <math.h>
#include <stdint.h>
#if defined(__riscv) && defined(JOS_HARD_FLOAT)
#include <jos/fp.h>
#endif

void __jlibc_bessel_phase(double x, double* s, double* c);

static inline double jlibc_poly(const double* c, unsigned count, double t) {
    double y = c[0];
    for (unsigned i = 1; i < count; ++i)
        y = y * t + c[i];
    return y;
}

#define JLIBC_POLY(c, t) jlibc_poly((c), sizeof(c) / sizeof((c)[0]), (t))

// ==============================================================================
// 0. EXACT SPLIT CONSTANTS (IEEE 754 BINARY64)
// ==============================================================================

// High + low 106-bit split of pi, pi/2, and pi/4.
#define JLIBC_PI_HI      0x1.921fb54442d18p+1
#define JLIBC_PI_LO      0x1.1a62633145c07p-53
#define JLIBC_PIO2_HI    0x1.921fb54442d18p+0
#define JLIBC_PIO2_LO    0x1.1a62633145c07p-54
#define JLIBC_PIO4_HI    0x1.921fb54442d18p-1
#define JLIBC_PIO4_LO    0x1.1a62633145c07p-55
#define JLIBC_3PIO4_HI   (3.0 * JLIBC_PIO4_HI)
#define JLIBC_INV_PIO2   0.63661977236758134308  // 2 / pi

// Cody-Waite split of ln(2): JLIBC_LN2_HI has 33 significant bits so that
// k * JLIBC_LN2_HI is exact for all |k| <= 2048.
#define JLIBC_INV_LN2    1.44269504088896340736  // 1 / ln(2) = log2(e)
#define JLIBC_INV_LN10   0.43429448190325182765  // 1 / ln(10) = log10(e)
#define JLIBC_LN2_HI     0x1.62e42feep-1
#define JLIBC_LN2_LO     0x1.a39ef35793c76p-33

// 33-bit non-overlapping Cody-Waite chunks of pi/2 (exact product for |n| < 2^20).
// Covers 162 bits of pi/2: 0x1.921fb544 42d18469 898cc517 01b839a2 52049c11...
#define JLIBC_PIO2_1     0x1.921fb544p+0
#define JLIBC_PIO2_2     0x1.0b4611a6p-34
#define JLIBC_PIO2_3     0x1.3198a2e0p-69
#define JLIBC_PIO2_4     0x1.b839a252p-104
#define JLIBC_PIO2_5     0x1.27044p-142


// ==============================================================================
// 1. BIT-CASTING & BASIC SIGN/MAGNITUDE HELPERS
// ==============================================================================

// Reinterprets an IEEE 754 double as its raw 64-bit representation.
static inline uint64_t jlibc_f64_to_u64(double x) {
    union { double d; uint64_t u; } v = { .d = x };
    return v.u;
}

// Reinterprets a raw 64-bit pattern as an IEEE 754 double.
static inline double jlibc_u64_to_f64(uint64_t u) {
    union { uint64_t u; double d; } v = { .u = u };
    return v.d;
}

// Reinterprets an IEEE 754 float as its raw 32-bit representation.
static inline uint32_t jlibc_f32_to_u32(float x) {
    union { float f; uint32_t u; } v = { .f = x };
    return v.u;
}

// Reinterprets a raw 32-bit pattern as an IEEE 754 float.
static inline float jlibc_u32_to_f32(uint32_t u) {
    union { uint32_t u; float f; } v = { .u = u };
    return v.f;
}

// Returns |x| by clearing the IEEE 754 sign bit.
static inline double jlibc_fabs_f64(double x) {
    return jlibc_u64_to_f64(jlibc_f64_to_u64(x) & 0x7FFFFFFFFFFFFFFFULL);
}

// Returns |x| for binary32 by clearing the IEEE 754 sign bit.
static inline float jlibc_fabs_f32(float x) {
    return jlibc_u32_to_f32(jlibc_f32_to_u32(x) & 0x7FFFFFFFU);
}

// Returns a value with the magnitude of x and the sign bit of y.
static inline double jlibc_copysign_f64(double x, double y) {
    uint64_t mag = jlibc_f64_to_u64(x) & 0x7FFFFFFFFFFFFFFFULL;
    uint64_t sgn = jlibc_f64_to_u64(y) & 0x8000000000000000ULL;
    return jlibc_u64_to_f64(mag | sgn);
}

// Exact signed-zero-preserving helper for float.
static inline float jlibc_copysign_f32(float x, float y) {
    uint32_t mag = jlibc_f32_to_u32(x) & 0x7FFFFFFFU;
    uint32_t sgn = jlibc_f32_to_u32(y) & 0x80000000U;
    return jlibc_u32_to_f32(mag | sgn);
}


// ==============================================================================
// 2. ERROR REPORTING & SCALING HELPERS
// ==============================================================================

// Reports a domain error (errno = EDOM) and returns a quiet NaN (raising
// FE_INVALID on IEEE 754 hardware).
static inline double jlibc_domain_error(double x) {
    errno = EDOM;
    return (x - x) / (x - x);
}

// Reports an overflow range error (errno = ERANGE), raises FE_OVERFLOW, and
// returns HUGE_VAL with the sign of sign_src.
static inline double jlibc_range_overflow_f64(double sign_src) {
    errno = ERANGE;
    volatile double big = 1.0e300;
    return jlibc_copysign_f64(big * big, sign_src);
}

// Reports an underflow range error (errno = ERANGE), raises FE_UNDERFLOW, and
// returns 0.0 with the sign of sign_src.
static inline double jlibc_range_underflow_f64(double sign_src) {
    errno = ERANGE;
    volatile double tiny = 1.0e-300;
    return jlibc_copysign_f64(tiny * tiny, sign_src);
}

// Reports a pole error (errno = ERANGE), raises FE_DIVBYZERO, and returns
// +/- HUGE_VAL with the sign of sign_src.
static inline double jlibc_pole_error_f64(double sign_src) {
    errno = ERANGE;
    volatile double z = 0.0;
    return jlibc_copysign_f64(1.0 / z, sign_src);
}

// Multiplies normal finite x by 2^k with a single final rounding even across
// overflow and gradual underflow (for k in [-1075, 1024]).
static inline double jlibc_ldexp_normal_f64(double x, int k) {
    if (k > 1023 || k < -1022) {
        int    k1 = k / 2;
        int    k2 = k - k1;
        double s1 = jlibc_u64_to_f64((uint64_t)(k1 + 1023) << 52);
        double s2 = jlibc_u64_to_f64((uint64_t)(k2 + 1023) << 52);
        return (x * s1) * s2;
    }
    return x * jlibc_u64_to_f64((uint64_t)(k + 1023) << 52);
}


// ==============================================================================
// 3. ERROR-FREE TRANSFORMATIONS & SHARED POLYNOMIALS
// ==============================================================================

// Computes s = fl(a + b) and *err such that a + b == s + *err exactly.
static inline double jlibc_two_sum(double a, double b, double* err) {
    double s  = a + b;
    double bb = s - a;
    *err = (a - (s - bb)) + (b - bb);
    return s;
}

// Computes p = fl(a * b) and *err such that a * b == p + *err exactly
// via Veltkamp/Dekker splitting (caller ensures |a|, |b| do not overflow
// when multiplied by 2^27 + 1).
static inline double jlibc_two_prod(double a, double b, double* err) {
    const double split = 134217729.0;  // 2^27 + 1
    double p    = a * b;
    double ca   = split * a;
    double a_hi = ca - (ca - a);
    double a_lo = a - a_hi;
    double cb   = split * b;
    double b_hi = cb - (cb - b);
    double b_lo = b - b_hi;
    *err = ((a_hi * b_hi - p) + a_hi * b_lo + a_lo * b_hi) + a_lo * b_lo;
    return p;
}

// Computes z * (1/3 + z/5 + ... + z^9/21) for log/log1p/atanh series with z = s^2.
static inline double jlibc_log_series_f64(double z) {
    return z * (1.0 / 3.0 + z * (1.0 / 5.0 + z * (1.0 / 7.0 +
           z * (1.0 / 9.0 + z * (1.0 / 11.0 + z * (1.0 / 13.0 +
           z * (1.0 / 15.0 + z * (1.0 / 17.0 + z * (1.0 / 19.0 +
           z / 21.0)))))))));
}

// Evaluates exp(r) - 1 - r on |r| <= ln(2)/2 using Taylor terms up to r^16 / 16!
// (remainder < 2^-74).
static inline double jlibc_exp_poly_f64(double r) {
    return r * r * (1.0 / 2.0 + r * (1.0 / 6.0 + r * (1.0 / 24.0 +
           r * (1.0 / 120.0 + r * (1.0 / 720.0 + r * (1.0 / 5040.0 +
           r * (1.0 / 40320.0 + r * (1.0 / 362880.0 +
           r * (1.0 / 3628800.0 + r * (1.0 / 39916800.0 +
           r * (1.0 / 479001600.0 + r * (1.0 / 6227020800.0 +
           r * (1.0 / 87178291200.0 + r * (1.0 / 1307674368000.0 +
           r / 20922789888000.0))))))))))))));
}


// ==============================================================================
// 4. INTERNAL HARDWARE / SOFTWARE SQUARE ROOT (POSITIVE FINITE x)
// ==============================================================================

// Computes sqrt(x) for finite x > 0 without referencing external sqrt().
static inline double jlibc_sqrt_pos(double x) {
#if defined(__riscv) && defined(JOS_HARD_FLOAT)
    return jos_sqrt(x);
#elif defined(__x86_64__)
    __asm__ volatile("sqrtsd %0, %0" : "+x"(x));
    return x;
#elif defined(__aarch64__)
    double r;
    __asm__ volatile("fsqrt %d0, %d1" : "=w"(r) : "w"(x));
    return r;
#elif defined(__riscv) && defined(__riscv_flen) && (__riscv_flen >= 64)
    double r;
    __asm__ volatile("fsqrt.d %0, %1" : "=f"(r) : "f"(x));
    return r;
#else
    // Portable Newton-Raphson fallback with exact exponent halving.
    uint64_t u = jlibc_f64_to_u64(x);
    int exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp == -1023) {
        // Normalize subnormal input into normal range.
        x *= 0x1.0p+54;
        u = jlibc_f64_to_u64(x);
        exp = (int)((u >> 52) & 0x7FFU) - 1023 - 54;
    }
    uint64_t mant = u & 0x000FFFFFFFFFFFFFULL;
    double m = jlibc_u64_to_f64((1023ULL << 52) | mant);  // m in [1, 2)
    if (exp & 1) {
        m *= 2.0;                                         // m in [2, 4)
        exp -= 1;
    }
    double y = 1.5;
    for (int i = 0; i < 8; ++i) {
        y = 0.5 * (y + m / y);
    }
    uint64_t yu = jlibc_f64_to_u64(y);
    int yexp = (int)((yu >> 52) & 0x7FFU) + (exp / 2);
    return jlibc_u64_to_f64(((uint64_t)yexp << 52) | (yu & 0x000FFFFFFFFFFFFFULL));
#endif
}

#endif
