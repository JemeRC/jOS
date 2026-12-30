// File: ./jLibC/src/math/math_hyp.c
// ==============================================================================
// jLibC Hyperbolic Functions Implementation (math.h Section 3)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements acosh, asinh, atanh, cosh, sinh, and tanh (double,
//              float, and long double variants) using IEEE 754 binary64
//              exp/expm1/log/log1p kernels to avoid cancellation near zero and
//              premature overflow near ln(DBL_MAX).
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 0. INTERNAL SCALING & KERNEL HELPERS
// ==============================================================================

// Computes exp(x) * 2^extra_k for finite x (extra_k in {-1, 0}).
// extra_k = -1 allows cosh/sinh to evaluate exp(|x|)/2 in (709.78, 710.48]
// without overflowing the intermediate exp(|x|).
static double jlibc_exp_scaled_f64(double x, int extra_k) {
    if (x > 715.0) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (x < -750.0) {
        return 0.0;
    }
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return jlibc_ldexp_normal_f64(1.0 + x, extra_k);
    }

    double fn   = x * JLIBC_INV_LN2;
    int    k    = (int)((fn >= 0.0) ? (fn + 0.5) : (fn - 0.5));
    double dk   = (double)k;
    double r_hi = x - dk * JLIBC_LN2_HI;
    double r_lo = -dk * JLIBC_LN2_LO;
    double c;
    double r    = jlibc_two_sum(r_hi, r_lo, &c);
    double er   = 1.0 + (r + (jlibc_exp_poly_f64(r) + c * (1.0 + r)));

    int k_tot = k + extra_k;
    if (k_tot > 1024) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (k_tot < -1075) {
        return 0.0;
    }
    return jlibc_ldexp_normal_f64(er, k_tot);
}

// Computes exp(x) - 1 with full precision near x = 0.
static double jlibc_expm1_local_f64(double x) {
    if (jlibc_fabs_f64(x) < 0x1.0p-54) {
        return x;  // Preserves -0.0 and tiny subnormals.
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
    return jlibc_exp_scaled_f64(x, 0) - 1.0;
}

// Computes ln(1 + x) for finite x > -1 with full precision near x = 0.
static double jlibc_log1p_local_f64(double x) {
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


// ==============================================================================
// 1. INVERSE HYPERBOLIC FUNCTIONS
// ==============================================================================

double acosh(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x < 1.0) {
        return jlibc_domain_error(x);
    }
    if (x == 1.0) {
        return 0.0;
    }
    if (isinf(x)) {
        return x;
    }
    if (x >= 0x1.0p+28) {
        return log(x) + (JLIBC_LN2_HI + JLIBC_LN2_LO);
    }
    if (x > 2.0) {
        double t = x * x;
        return log(2.0 * x - 1.0 / (x + jlibc_sqrt_pos(t - 1.0)));
    }
    // 1 < x <= 2: t = x - 1 is exact by Sterbenz's lemma.
    double t = x - 1.0;
    return jlibc_log1p_local_f64(t + jlibc_sqrt_pos(2.0 * t + t * t));
}

float acoshf(float x) {
    return (float)acosh((double)x);
}

long double acoshl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    // Check domain in long double before narrowing so values like
    // 1.0L - 1e-18L do not silently round up to 1.0.
    if (x < 1.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (x == 1.0L) {
        return 0.0L;
    }
    if (isinf(x)) {
        return x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)acosh((double)x);
}

double asinh(double x) {
    if (isnan(x) || isinf(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-28) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }

    double w;
    if (ax >= 0x1.0p+28) {
        w = log(ax) + (JLIBC_LN2_HI + JLIBC_LN2_LO);
    } else if (ax > 2.0) {
        w = log(2.0 * ax + 1.0 / (ax + jlibc_sqrt_pos(ax * ax + 1.0)));
    } else {
        double t = ax * ax;
        w = jlibc_log1p_local_f64(ax + t / (1.0 + jlibc_sqrt_pos(1.0 + t)));
    }
    return jlibc_copysign_f64(w, x);
}

float asinhf(float x) {
    return (float)asinh((double)x);
}

long double asinhl(long double x) {
    if (isnan(x) || isinf(x)) {
        return x + x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)asinh((double)x);
}

double atanh(double x) {
    if (isnan(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (ax > 1.0) {
        return jlibc_domain_error(x);
    }
    if (ax == 1.0) {
        return jlibc_pole_error_f64(x);
    }
    if (ax < 0x1.0p-28) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }

    double t;
    if (ax < 0.5) {
        double two_ax = ax + ax;
        t = 0.5 * jlibc_log1p_local_f64(two_ax + (two_ax * ax) / (1.0 - ax));
    } else {
        t = 0.5 * jlibc_log1p_local_f64((ax + ax) / (1.0 - ax));
    }
    return jlibc_copysign_f64(t, x);
}

float atanhf(float x) {
    return (float)atanh((double)x);
}

long double atanhl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    // Check domain and poles in long double before narrowing.
    if (x > 1.0L || x < -1.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    if (x == 1.0L || x == -1.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return signbit(x) ? (-1.0L / z) : (1.0L / z);
    }

    double dx = (double)x;
    if (dx == 1.0 || dx == -1.0) {
        // Avoid a false pole error for values like 1.0L - 1e-18L.
        long double ax  = (x < 0.0L) ? -x : x;
        double      res = 0.5 * log((double)((1.0L + ax) / (1.0L - ax)));
        return (x < 0.0L) ? -(long double)res : (long double)res;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)atanh(dx);
}


// ==============================================================================
// 2. HYPERBOLIC FUNCTIONS
// ==============================================================================

double cosh(double x) {
    if (isnan(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (isinf(ax)) {
        return ax;  // +inf without setting errno.
    }
    if (ax < 0x1.0p-27) {
        return 1.0;
    }
    if (ax <= 0.34657359027997265) {
        double t = jlibc_expm1_local_f64(ax);
        double w = 1.0 + t;
        return 1.0 + (t * t) / (w + w);
    }
    if (ax < 22.0) {
        double t = jlibc_exp_scaled_f64(ax, 0);
        return 0.5 * t + 0.5 / t;
    }
    if (ax <= 709.78271289338397) {
        return 0.5 * jlibc_exp_scaled_f64(ax, 0);
    }
    if (ax <= 715.0) {
        double r = jlibc_exp_scaled_f64(ax, -1);
        if (isinf(r)) {
            errno = ERANGE;
        }
        return r;
    }
    return jlibc_range_overflow_f64(1.0);
}

float coshf(float x) {
    double r = cosh((double)x);
    float  f = (float)r;
    if (isinf(f) && isfinite(x)) {
        errno = ERANGE;
    }
    return f;
}

long double coshl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x < 0.0L) ? -x : x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)cosh((double)x);
}

double sinh(double x) {
    if (isnan(x) || isinf(x)) {
        return x + x;  // Preserves +/-inf without setting errno.
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-28) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }

    double res;
    if (ax < 1.0) {
        double t = jlibc_expm1_local_f64(ax);
        res = 0.5 * (t + t / (t + 1.0));
    } else if (ax < 22.0) {
        double t = jlibc_exp_scaled_f64(ax, 0);
        res = 0.5 * t - 0.5 / t;
    } else if (ax <= 709.78271289338397) {
        res = 0.5 * jlibc_exp_scaled_f64(ax, 0);
    } else if (ax <= 715.0) {
        res = jlibc_exp_scaled_f64(ax, -1);
        if (isinf(res)) {
            errno = ERANGE;
        }
    } else {
        return jlibc_range_overflow_f64(x);
    }
    return jlibc_copysign_f64(res, x);
}

float sinhf(float x) {
    double r = sinh((double)x);
    float  f = (float)r;
    if (isinf(f) && isfinite(x)) {
        errno = ERANGE;
    }
    return f;
}

long double sinhl(long double x) {
    if (isnan(x) || isinf(x)) {
        return x + x;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)sinh((double)x);
}

double tanh(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_copysign_f64(1.0, x);
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-28) {
        return x;  // Preserves -0.0 and tiny subnormals.
    }

    double res;
    if (ax < 1.0) {
        double t = jlibc_expm1_local_f64(-2.0 * ax);
        res = -t / (t + 2.0);
    } else if (ax < 22.0) {
        double t = jlibc_expm1_local_f64(2.0 * ax);
        res = 1.0 - 2.0 / (t + 2.0);
    } else {
        res = 1.0;
    }
    return jlibc_copysign_f64(res, x);
}

float tanhf(float x) {
    return (float)tanh((double)x);
}

long double tanhl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return signbit(x) ? -1.0L : 1.0L;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)tanh((double)x);
}