// File: ./jLibC/src/math/math_bessel.c
// ==============================================================================
// jLibC POSIX/XSI Bessel Functions Implementation (math.h Section 13)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements Bessel functions of the first kind (j0, j1, jn) and
//              second kind (y0, y1, yn) using power series below 6 and
//              polynomial approximations to the Hankel amplitudes above it.
// ==============================================================================

#include "math_internal.h"
#include "math_tables.h"

#define JLIBC_EULER_GAMMA 0.57721566490153286061
#define JLIBC_2_OVER_PI   0.63661977236758134308

static inline double jlibc_bessel_pole(double sign_src) {
    errno = ERANGE;
    volatile double z = 0.0;
    return jlibc_copysign_f64(1.0 / z, sign_src);
}

static inline double jlibc_bessel_norm_pos(double x, int* exp_bias) {
    if (x < 0x1.0p-1022) {
        *exp_bias = -54;
        return x * 0x1.0p+54;
    }
    *exp_bias = 0;
    return x;
}

// For x >= 6 the slowly varying Hankel amplitudes are smooth in 6/x.
// The order-one phase is the order-zero phase rotated by -pi/2.
static double jlibc_hankel(double x, int order, int second_kind) {
    double t = 6.0 / x - 0.5;
    double p = order ? JLIBC_POLY(bessel_p1, t) : JLIBC_POLY(bessel_p0, t);
    double q = order ? JLIBC_POLY(bessel_q1, t) : JLIBC_POLY(bessel_q0, t);
    double s, c;
    __jlibc_bessel_phase(x, &s, &c);
    if (order) {
        double tmp = c;
        c = s;
        s = -tmp;
    }
    double v = second_kind ? p * s + q * c : p * c - q * s;
    return (0.79788456080286535588 / jlibc_sqrt_pos(x)) * v;
}

static double jlibc_j0_series(double x) {
    double z    = -0.25 * x * x;
    double term = 1.0;
    double sum  = 1.0;
    for (int k = 1; k < 140; ++k) {
        double dk = (double)k;
        term *= z / (dk * dk);
        sum  += term;
        if (jlibc_fabs_f64(term) <= jlibc_fabs_f64(sum) * 0x1.0p-54) {
            break;
        }
    }
    return sum;
}

static double jlibc_j1_series_unit(double x) {
    double z    = -0.25 * x * x;
    double term = 1.0;
    double sum  = 1.0;
    for (int k = 1; k < 140; ++k) {
        double dk = (double)k;
        term *= z / (dk * (dk + 1.0));
        sum  += term;
        if (jlibc_fabs_f64(term) <= jlibc_fabs_f64(sum) * 0x1.0p-54) {
            break;
        }
    }
    return 0.5 * x * sum;
}

static double jlibc_y0_series(double x) {
    int    bias = 0;
    double xn   = jlibc_bessel_norm_pos(x, &bias);
    double z    = -0.25 * xn * xn;
    double term = 1.0;
    double jsum = 1.0;
    double ysum = 0.0;
    double hk   = 0.0;

    for (int k = 1; k < 140; ++k) {
        double dk = (double)k;
        term *= z / (dk * dk);
        hk   += 1.0 / dk;
        jsum += term;
        double yadd = -term * hk;
        ysum += yadd;
        if (jlibc_fabs_f64(term) <= jlibc_fabs_f64(jsum) * 0x1.0p-54 &&
            jlibc_fabs_f64(yadd) <= jlibc_fabs_f64(ysum) * 0x1.0p-54) {
            break;
        }
    }
    double log_term = log(0.5 * xn) + (double)bias * (JLIBC_LN2_HI + JLIBC_LN2_LO);
    return JLIBC_2_OVER_PI * ((log_term + JLIBC_EULER_GAMMA) * jsum + ysum);
}

static double jlibc_y1_series(double x) {
    if (x < 0x1p-54) {
        double r = -JLIBC_2_OVER_PI / x;
        if (isinf(r)) errno = ERANGE;
        return r;
    }
    double xn = x;
    double z    = -0.25 * xn * xn;
    double term = 1.0;
    double jsum = 1.0;
    double hk   = 0.0;
    double hk1  = 1.0;
    double ysum = hk + hk1;

    for (int k = 1; k < 140; ++k) {
        double dk = (double)k;
        term *= z / (dk * (dk + 1.0));
        hk    = hk1;
        hk1  += 1.0 / (dk + 1.0);
        jsum += term;
        double yadd = term * (hk + hk1);
        ysum += yadd;
        if (jlibc_fabs_f64(term) <= jlibc_fabs_f64(jsum) * 0x1.0p-54 &&
            jlibc_fabs_f64(yadd) <= jlibc_fabs_f64(ysum) * 0x1.0p-54) {
            break;
        }
    }
    double log_term = log(0.5 * xn);
    double j1_val   = 0.5 * xn * jsum;
    double inv_x    = 1.0 / xn;
    return JLIBC_2_OVER_PI * ((log_term + JLIBC_EULER_GAMMA) * j1_val
                              - inv_x - 0.25 * xn * ysum);
}

double j0(double x) {
    if (isnan(x)) return x + x;
    double ax = jlibc_fabs_f64(x);
    if (isinf(ax)) return 0.0;
    if (ax < 0x1.0p-27) return 1.0;
    return ax < 6.0 ? jlibc_j0_series(ax) : jlibc_hankel(ax, 0, 0);
}

double j1(double x) {
    if (isnan(x)) return x + x;
    double ax = jlibc_fabs_f64(x);
    if (isinf(ax)) return jlibc_copysign_f64(0.0, x);
    if (ax < 0x1.0p-27) return 0.5 * x;

    double res = ax < 6.0 ? jlibc_j1_series_unit(ax) : jlibc_hankel(ax, 1, 0);
    return signbit(x) ? -res : res;
}

double jn(int order, double x) {
    int64_t n = order;
    if (isnan(x)) return x + x;

    int sign = 1;
    if (n < 0) {
        n = -n;
        if (n & 1) sign = -1;
    }
    if (n == 0) return j0(x);
    if (n == 1) return (sign > 0) ? j1(x) : -j1(x);

    if (signbit(x)) {
        x = -x;
        if (n & 1) sign = -sign;
    }
    // With n >= 2 the leading term (x/2)^n / n! rounds to zero here.
    if (x < 0x1p-538 || isinf(x) || (n > 1024 && x < 0.25 * (double)n))
        return sign > 0 ? 0.0 : -0.0;

    double res;
    if ((double)n <= x) {
        double b0 = j0(x);
        double b1 = j1(x);
        double b2 = 0.0;
        for (int64_t i = 1; i < n; ++i) {
            b2 = (2.0 * (double)i / x) * b1 - b0;
            b0 = b1;
            b1 = b2;
        }
        res = b1;
    } else {
        int64_t m     = 2 * ((n + (int)jlibc_sqrt_pos(40.0 * (double)n)) / 2 + 2);
        double bj_p   = 0.0;
        double bj     = 1.0;
        double sum    = 0.0;
        double target = 0.0;

        for (int64_t j = m; j >= 1; --j) {
            double bj_m = (2.0 * (double)j / x) * bj - bj_p;
            bj_p = bj;
            bj   = bj_m;
            if (jlibc_fabs_f64(bj) > 1.0e100) {
                bj     *= 1.0e-100;
                bj_p   *= 1.0e-100;
                target *= 1.0e-100;
                sum    *= 1.0e-100;
            }
            if ((j - 1) > 0 && ((j - 1) & 1) == 0) {
                sum += bj;
            }
            if (j - 1 == n) {
                target = bj;
            }
        }
        double norm = bj + 2.0 * sum;
        if (norm == 0.0) return 0.0;
        res = target / norm;
    }

    return (sign > 0) ? res : -res;
}

double y0(double x) {
    if (isnan(x)) return x + x;
    if (x < 0.0) return jlibc_domain_error(x);
    if (x == 0.0) return jlibc_bessel_pole(-1.0);
    if (isinf(x)) return 0.0;

    return x < 6.0 ? jlibc_y0_series(x) : jlibc_hankel(x, 0, 1);
}

double y1(double x) {
    if (isnan(x)) return x + x;
    if (x < 0.0) return jlibc_domain_error(x);
    if (x == 0.0) return jlibc_bessel_pole(-1.0);
    if (isinf(x)) return 0.0;

    return x < 6.0 ? jlibc_y1_series(x) : jlibc_hankel(x, 1, 1);
}

double yn(int order, double x) {
    int64_t n = order;
    if (isnan(x)) return x + x;
    if (x < 0.0) return jlibc_domain_error(x);
    if (x == 0.0) {
        int neg_inf = (n >= 0) || ((n & 1) == 0);
        return jlibc_bessel_pole(neg_inf ? -1.0 : 1.0);
    }
    if (isinf(x)) return 0.0;

    int sign = 1;
    if (n < 0) {
        n = -n;
        if (n & 1) sign = -1;
    }
    if (n == 0) return y0(x);
    if (n == 1) return (sign > 0) ? y1(x) : -y1(x);

    double b0 = y0(x);
    double b1 = y1(x);
    double b2 = 0.0;
    for (int64_t i = 1; i < n; ++i) {
        if (isinf(b1)) break;
        b2 = (2.0 * (double)i / x) * b1 - b0;
        b0 = b1;
        b1 = b2;
    }
    return (sign > 0) ? b1 : -b1;
}
