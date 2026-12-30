// File: ./jLibC/src/math/math_exp.c
// ==============================================================================
// jLibC Exponential, Logarithmic & Exponent Manipulation (math.h Section 4)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements exp, exp2, expm1, frexp, ilogb, ldexp, log, log10,
//              log1p, log2, logb, modf, scalbn, and scalbln (double, float,
//              and long double variants) per ISO C11/C17 using IEEE 754
//              binary64 bit manipulation and Cody-Waite range reduction.
// ==============================================================================

#include <limits.h>
#include "math_internal.h"

// ==============================================================================
// 1. EXPONENTIAL FUNCTIONS (exp, exp2, expm1)
// ==============================================================================

double exp(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0) ? x : 0.0;
    }
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return 1.0 + x;
    }
    if (x > 709.78271289338397) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (x < -745.1332191019412) {
        return jlibc_range_underflow_f64(1.0);
    }

    double fn   = x * JLIBC_INV_LN2;
    int    k    = (int)((fn >= 0.0) ? (fn + 0.5) : (fn - 0.5));
    double dk   = (double)k;
    double r_hi = x - dk * JLIBC_LN2_HI;
    double r_lo = -dk * JLIBC_LN2_LO;
    double c;
    double r    = jlibc_two_sum(r_hi, r_lo, &c);
    double er   = 1.0 + (r + (jlibc_exp_poly_f64(r) + c * (1.0 + r)));

    return jlibc_ldexp_normal_f64(er, k);
}

float expf(float x) {
    double r = exp((double)x);
    float  f = (float)r;
    if (isfinite(x)) {
        if (isinf(f)) {
            errno = ERANGE;
        } else if (f == 0.0f) {
            errno = ERANGE;
        }
    }
    return f;
}

long double expl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0L) ? x : 0.0L;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)exp((double)x);
}

double exp2(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0) ? x : 0.0;
    }
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return 1.0;
    }
    if (x >= 1024.0) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (x < -1075.0) {
        return jlibc_range_underflow_f64(1.0);
    }

    int    k  = (int)((x >= 0.0) ? (x + 0.5) : (x - 0.5));
    double f  = x - (double)k;  // Exact by Sterbenz's lemma, |f| <= 0.5.
    double r  = f * (JLIBC_LN2_HI + JLIBC_LN2_LO);
    double er = 1.0 + (r + jlibc_exp_poly_f64(r));

    return jlibc_ldexp_normal_f64(er, k);
}

float exp2f(float x) {
    double r = exp2((double)x);
    float  f = (float)r;
    if (isfinite(x)) {
        if (isinf(f) || f == 0.0f) {
            errno = ERANGE;
        }
    }
    return f;
}

long double exp2l(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0L) ? x : 0.0L;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)exp2((double)x);
}

double expm1(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0) ? x : -1.0;
    }
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }
    if (x > 709.78271289338397) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (x < -37.0) {
        return -1.0;
    }
    if (jlibc_fabs_f64(x) <= 0.5) {
        double p = x * x * (1.0 / 2.0 + x * (1.0 / 6.0 + x * (1.0 / 24.0 +
                   x * (1.0 / 120.0 + x * (1.0 / 720.0 + x * (1.0 / 5040.0 +
                   x * (1.0 / 40320.0 + x * (1.0 / 362880.0 +
                   x * (1.0 / 3628800.0 + x * (1.0 / 39916800.0 +
                   x * (1.0 / 479001600.0 + x * (1.0 / 6227020800.0 +
                   x * (1.0 / 87178291200.0 + x * (1.0 / 1307674368000.0 +
                   x * (1.0 / 20922789888000.0 +
                   x * (1.0 / 355687428096000.0 +
                   x / 6402373705728000.0))))))))))))))));
        return x + p;
    }
    return exp(x) - 1.0;
}

float expm1f(float x) {
    double r = expm1((double)x);
    float  f = (float)r;
    if (isfinite(x) && isinf(f)) {
        errno = ERANGE;
    }
    return f;
}

long double expm1l(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0L) ? x : -1.0L;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)expm1((double)x);
}


// ==============================================================================
// 2. LOGARITHMIC FUNCTIONS (log, log10, log1p, log2)
// ==============================================================================

double log(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0) {
        return jlibc_pole_error_f64(-1.0);
    }
    if (x < 0.0) {
        return jlibc_domain_error(x);
    }
    if (isinf(x)) {
        return x;
    }
    if (x == 1.0) {
        return 0.0;
    }

    uint64_t u = jlibc_f64_to_u64(x);
    int      k = (int)((u >> 52) & 0x7FFU) - 1023;
    if (k == -1023) {
        // Normalize subnormal input into normal range.
        x *= 0x1.0p+54;
        u  = jlibc_f64_to_u64(x);
        k  = (int)((u >> 52) & 0x7FFU) - 1023 - 54;
    }

    double m = jlibc_u64_to_f64((1023ULL << 52) | (u & 0x000FFFFFFFFFFFFFULL));
    if (m > M_SQRT2) {
        m *= 0.5;
        ++k;
    }

    // m in [sqrt(1/2), sqrt(2)] => |s| <= 3 - 2*sqrt(2) ~= 0.1716.
    double f  = m - 1.0;
    double s  = f / (2.0 + f);
    double h  = 0.5 * f * f;
    double r  = jlibc_log_series_f64(s * s);
    double lm = f - (h - s * (h + 2.0 * r));
    double dk = (double)k;
    return (dk * JLIBC_LN2_LO + lm) + dk * JLIBC_LN2_HI;
}

float logf(float x) {
    return (float)log((double)x);
}

long double logl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return -1.0L / z;
    }
    if (x < 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)log((double)x);
}

double log1p(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < -1.0) {
        return jlibc_domain_error(x);
    }
    if (x == -1.0) {
        return jlibc_pole_error_f64(-1.0);
    }
    if (isinf(x)) {
        return x;
    }
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }
    if (jlibc_fabs_f64(x) <= 0.25) {
        double s = x / (2.0 + x);
        double h = 0.5 * x * x;
        double r = jlibc_log_series_f64(s * s);
        return x - (h - s * (h + 2.0 * r));
    }

    double c;
    double u   = jlibc_two_sum(1.0, x, &c);
    double res = log(u);
    if (c != 0.0) {
        res += c / u;
    }
    return res;
}

float log1pf(float x) {
    return (float)log1p((double)x);
}

long double log1pl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < -1.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (x == -1.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return -1.0L / z;
    }
    if (isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)log1p((double)x);
}

double log2(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0) {
        return jlibc_pole_error_f64(-1.0);
    }
    if (x < 0.0) {
        return jlibc_domain_error(x);
    }
    if (isinf(x)) {
        return x;
    }

    uint64_t u = jlibc_f64_to_u64(x);
    int      k = (int)((u >> 52) & 0x7FFU) - 1023;
    if (k == -1023) {
        x *= 0x1.0p+54;
        u  = jlibc_f64_to_u64(x);
        k  = (int)((u >> 52) & 0x7FFU) - 1023 - 54;
    }

    uint64_t mant = u & 0x000FFFFFFFFFFFFFULL;
    if (mant == 0ULL) {
        return (double)k;  // Exact integer result for powers of 2.
    }
    double m = jlibc_u64_to_f64((1023ULL << 52) | mant);
    return (double)k + log(m) * JLIBC_INV_LN2;
}

float log2f(float x) {
    return (float)log2((double)x);
}

long double log2l(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return -1.0L / z;
    }
    if (x < 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)log2((double)x);
}

double log10(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0) {
        return jlibc_pole_error_f64(-1.0);
    }
    if (x < 0.0) {
        return jlibc_domain_error(x);
    }
    if (isinf(x)) {
        return x;
    }
    if (x == 1.0) {
        return 0.0;
    }
    return log(x) * JLIBC_INV_LN10;
}

float log10f(float x) {
    return (float)log10((double)x);
}

long double log10l(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return -1.0L / z;
    }
    if (x < 0.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)log10((double)x);
}


// ==============================================================================
// 3. EXPONENT & FRACTION MANIPULATION (frexp, ilogb, ldexp, logb, modf, scalb*)
// ==============================================================================

double frexp(double x, int* exp) {
    uint64_t u   = jlibc_f64_to_u64(x);
    int      raw = (int)((u >> 52) & 0x7FFU);
    if (raw == 0x7FF) {
        return x;  // NaN or +/-inf: *exp is unspecified per ISO C.
    }
    if (raw == 0) {
        if ((u & 0x000FFFFFFFFFFFFFULL) == 0ULL) {
            *exp = 0;
            return x;  // Preserves -0.0.
        }
        // Normalize subnormal value into normal range.
        x   *= 0x1.0p+64;
        u    = jlibc_f64_to_u64(x);
        raw  = (int)((u >> 52) & 0x7FFU) - 64;
    }
    *exp = raw - 1022;
    u    = (u & 0x800FFFFFFFFFFFFFULL) | (1022ULL << 52);
    return jlibc_u64_to_f64(u);
}

float frexpf(float x, int* exp) {
    uint32_t u   = jlibc_f32_to_u32(x);
    int      raw = (int)((u >> 23) & 0xFFU);
    if (raw == 0xFF) {
        return x;
    }
    if (raw == 0) {
        if ((u & 0x007FFFFFU) == 0U) {
            *exp = 0;
            return x;
        }
        x   *= 0x1.0p+32f;
        u    = jlibc_f32_to_u32(x);
        raw  = (int)((u >> 23) & 0xFFU) - 32;
    }
    *exp = raw - 126;
    u    = (u & 0x807FFFFFU) | (126U << 23);
    return jlibc_u32_to_f32(u);
}

long double frexpl(long double x, int* exp) {
    double r = frexp((double)x, exp);
    return (long double)r;
}

int ilogb(double x) {
    if (x == 0.0) {
        errno = EDOM;
        return FP_ILOGB0;
    }
    if (isnan(x)) {
        errno = EDOM;
        return FP_ILOGBNAN;
    }
    if (isinf(x)) {
        errno = EDOM;
        return INT_MAX;
    }

    uint64_t u   = jlibc_f64_to_u64(x);
    int      raw = (int)((u >> 52) & 0x7FFU);
    if (raw == 0) {
        x   *= 0x1.0p+64;
        u    = jlibc_f64_to_u64(x);
        raw  = (int)((u >> 52) & 0x7FFU) - 64;
    }
    return raw - 1023;
}

int ilogbf(float x) {
    if (x == 0.0f) {
        errno = EDOM;
        return FP_ILOGB0;
    }
    if (isnan(x)) {
        errno = EDOM;
        return FP_ILOGBNAN;
    }
    if (isinf(x)) {
        errno = EDOM;
        return INT_MAX;
    }

    uint32_t u   = jlibc_f32_to_u32(x);
    int      raw = (int)((u >> 23) & 0xFFU);
    if (raw == 0) {
        x   *= 0x1.0p+32f;
        u    = jlibc_f32_to_u32(x);
        raw  = (int)((u >> 23) & 0xFFU) - 32;
    }
    return raw - 127;
}

int ilogbl(long double x) {
    return ilogb((double)x);
}

double logb(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_fabs_f64(x);  // +inf for both +/-inf.
    }
    if (x == 0.0) {
        return jlibc_pole_error_f64(-1.0);
    }

    uint64_t u   = jlibc_f64_to_u64(x);
    int      raw = (int)((u >> 52) & 0x7FFU);
    if (raw == 0) {
        x   *= 0x1.0p+64;
        u    = jlibc_f64_to_u64(x);
        raw  = (int)((u >> 52) & 0x7FFU) - 64;
    }
    return (double)(raw - 1023);
}

float logbf(float x) {
    return (float)logb((double)x);
}

long double logbl(long double x) {
    return (long double)logb((double)x);
}

double scalbn(double x, int n) {
    if (isnan(x) || isinf(x) || x == 0.0 || n == 0) {
        return x;
    }

    if (n > 2099) {
        return jlibc_range_overflow_f64(x);
    }
    if (n < -2099) {
        return jlibc_range_underflow_f64(x);
    }

    uint64_t u   = jlibc_f64_to_u64(x);
    int      raw = (int)((u >> 52) & 0x7FFU);
    if (raw == 0) {
        x   *= 0x1.0p+54;
        n   -= 54;
        u    = jlibc_f64_to_u64(x);
        raw  = (int)((u >> 52) & 0x7FFU);
    }

    int k = raw - 1023 + n;
    if (k > 1023) {
        return jlibc_range_overflow_f64(x);
    }
    if (k < -1075) {
        return jlibc_range_underflow_f64(x);
    }

    double m = jlibc_u64_to_f64((u & 0x800FFFFFFFFFFFFFULL) | (1023ULL << 52));
    double r = jlibc_ldexp_normal_f64(m, k);
    if (r == 0.0 && x != 0.0) {
        errno = ERANGE;
    }
    return r;
}

float scalbnf(float x, int n) {
    double r = scalbn((double)x, n);
    float  f = (float)r;
    if (isfinite(x) && x != 0.0f && (isinf(f) || f == 0.0f)) {
        errno = ERANGE;
    }
    return f;
}

long double scalbnl(long double x, int n) {
    return (long double)scalbn((double)x, n);
}

double scalbln(double x, long int n) {
    if (n > INT_MAX) {
        return scalbn(x, INT_MAX);
    }
    if (n < INT_MIN) {
        return scalbn(x, INT_MIN);
    }
    return scalbn(x, (int)n);
}

float scalblnf(float x, long int n) {
    if (n > INT_MAX) {
        return scalbnf(x, INT_MAX);
    }
    if (n < INT_MIN) {
        return scalbnf(x, INT_MIN);
    }
    return scalbnf(x, (int)n);
}

long double scalblnl(long double x, long int n) {
    if (n > INT_MAX) {
        return scalbnl(x, INT_MAX);
    }
    if (n < INT_MIN) {
        return scalbnl(x, INT_MIN);
    }
    return scalbnl(x, (int)n);
}

double ldexp(double x, int exp) {
    return scalbn(x, exp);
}

float ldexpf(float x, int exp) {
    return scalbnf(x, exp);
}

long double ldexpl(long double x, int exp) {
    return scalbnl(x, exp);
}

double modf(double x, double* iptr) {
    if (isnan(x)) {
        *iptr = x + x;
        return x + x;
    }
    if (isinf(x)) {
        *iptr = x;
        return jlibc_copysign_f64(0.0, x);
    }

    uint64_t u   = jlibc_f64_to_u64(x);
    int      exp = (int)((u >> 52) & 0x7FFU) - 1023;
    if (exp < 0) {
        // |x| < 1.0: integral part is signed zero, fractional part is x.
        *iptr = jlibc_copysign_f64(0.0, x);
        return x;
    }
    if (exp >= 52) {
        // No fractional bits remain in binary64.
        *iptr = x;
        return jlibc_copysign_f64(0.0, x);
    }

    uint64_t mask = ~((1ULL << (52 - exp)) - 1ULL);
    double   i    = jlibc_u64_to_f64(u & mask);
    *iptr = i;
    return jlibc_copysign_f64(x - i, x);
}

float modff(float x, float* iptr) {
    if (isnan(x)) {
        *iptr = x + x;
        return x + x;
    }
    if (isinf(x)) {
        *iptr = x;
        return (float)jlibc_copysign_f64(0.0, (double)x);
    }

    uint32_t u   = jlibc_f32_to_u32(x);
    int      exp = (int)((u >> 23) & 0xFFU) - 127;
    if (exp < 0) {
        *iptr = jlibc_u32_to_f32(u & 0x80000000U);
        return x;
    }
    if (exp >= 23) {
        *iptr = x;
        return jlibc_u32_to_f32(u & 0x80000000U);
    }

    uint32_t mask = ~((1U << (23 - exp)) - 1U);
    float    i    = jlibc_u32_to_f32(u & mask);
    *iptr = i;
    return (x == i) ? jlibc_u32_to_f32(u & 0x80000000U) : (x - i);
}

long double modfl(long double x, long double* iptr) {
    double ip;
    double fp = modf((double)x, &ip);
    *iptr = (long double)ip;
    return (long double)fp;
}