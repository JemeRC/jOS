// File: ./jLibC/src/math/math_bessel.c
// ==============================================================================
// jLibC POSIX/XSI Bessel Functions Implementation (math.h Section 13)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements Bessel functions of the first kind (j0, j1, jn) and
//              second kind (y0, y1, yn) using power series for small/moderate
//              arguments, Hankel asymptotic expansion with explicit a_k terms,
//              smooth blending on [10, 14], and subnormal guards.
// ==============================================================================

#include "math_internal.h"

#define JLIBC_EULER_GAMMA 0.57721566490153286061
#define JLIBC_2_OVER_PI   0.63661977236758134308
#define JLIBC_PI_4        0.785398163397448278999
#define JLIBC_TWO_PI      6.283185307179586476925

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

static void jlibc_bessel_sincos_phase(double z, double phase_pi4,
                                      double* s_out, double* c_out) {
    if (z > 1.0e14) {
        *s_out = 0.0;
        *c_out = 0.0;
        return;
    }
    double r = (z <= 1.0e8) ? remainder(z, JLIBC_TWO_PI) : fmod(z, JLIBC_TWO_PI);
    double angle = r - phase_pi4 * JLIBC_PI_4;
    *s_out = sin(angle);
    *c_out = cos(angle);
}

// Abramowitz & Stegun 9.2.9-9.2.10:
//   P(nu, z) = sum_{k=0} (-1)^k * a_{2k}   / z^{2k}
//   Q(nu, z) = sum_{k=0} (-1)^k * a_{2k+1} / z^{2k+1}
//   a_0 = 1, a_k = a_{k-1} * (4*nu^2 - (2k - 1)^2) / (8*k)
static void jlibc_hankel_pq(double nu, double z, double* p_out, double* q_out) {
    double mu    = 4.0 * nu * nu;
    double inv_z = 1.0 / z;
    double a     = 1.0;
    double z_pow = 1.0;

    double p     = 1.0;
    double q     = 0.0;
    double sign  = 1.0;

    for (int k = 1; k <= 24; ++k) {
        double odd = 2.0 * (double)k - 1.0;
        a *= (mu - odd * odd) / (8.0 * (double)k);
        z_pow *= inv_z;
        double term = a * z_pow;

        if ((k & 1) == 1) {
            q += sign * term;
        } else {
            sign = -sign;
            p += sign * term;
        }

        if (jlibc_fabs_f64(term) <= 0x1.0p-54 * (jlibc_fabs_f64(p) + jlibc_fabs_f64(q))) {
            break;
        }
        if (k > 6 && jlibc_fabs_f64(a) > 1.0e12) {
            break;
        }
    }

    *p_out = p;
    *q_out = q;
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

static double jlibc_j0_hankel(double x) {
    if (x > 1.0e14) {
        return 0.0;
    }
    double p, q, s, c;
    jlibc_hankel_pq(0.0, x, &p, &q);
    jlibc_bessel_sincos_phase(x, 1.0, &s, &c);
    return jlibc_sqrt_pos(JLIBC_2_OVER_PI / x) * (p * c - q * s);
}

static double jlibc_j1_hankel(double x) {
    if (x > 1.0e14) {
        return 0.0;
    }
    double p, q, s, c;
    jlibc_hankel_pq(1.0, x, &p, &q);
    jlibc_bessel_sincos_phase(x, 3.0, &s, &c);
    return jlibc_sqrt_pos(JLIBC_2_OVER_PI / x) * (p * c - q * s);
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
    double log_term = log(0.5 * xn) - (double)bias * (JLIBC_LN2_HI + JLIBC_LN2_LO);
    return JLIBC_2_OVER_PI * ((log_term + JLIBC_EULER_GAMMA) * jsum + ysum);
}

static double jlibc_y0_hankel(double x) {
    if (x > 1.0e14) {
        return 0.0;
    }
    double p, q, s, c;
    jlibc_hankel_pq(0.0, x, &p, &q);
    jlibc_bessel_sincos_phase(x, 1.0, &s, &c);
    return jlibc_sqrt_pos(JLIBC_2_OVER_PI / x) * (p * s + q * c);
}

static double jlibc_y1_series(double x) {
    if (x < 0x1.0p-1020) {
        return jlibc_bessel_pole(-1.0);
    }
    int    bias = 0;
    double xn   = jlibc_bessel_norm_pos(x, &bias);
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
    double log_term = log(0.5 * xn) - (double)bias * (JLIBC_LN2_HI + JLIBC_LN2_LO);
    double j1_val   = 0.5 * xn * jsum;
    double inv_x    = (bias != 0) ? (0x1.0p+54 / xn) : (1.0 / xn);
    return JLIBC_2_OVER_PI * ((log_term + JLIBC_EULER_GAMMA) * j1_val
                              - inv_x - 0.25 * xn * ysum);
}

static double jlibc_y1_hankel(double x) {
    if (x > 1.0e14) {
        return 0.0;
    }
    double p, q, s, c;
    jlibc_hankel_pq(1.0, x, &p, &q);
    jlibc_bessel_sincos_phase(x, 3.0, &s, &c);
    return jlibc_sqrt_pos(JLIBC_2_OVER_PI / x) * (p * s + q * c);
}

static double jlibc_blend_weight(double x) {
    if (x <= 10.0) return 0.0;
    if (x >= 14.0) return 1.0;
    double t = (x - 10.0) / 4.0;
    return 0.5 * (1.0 - cos(M_PI * t));
}

double j0(double x) {
    if (isnan(x)) return x + x;
    double ax = jlibc_fabs_f64(x);
    if (isinf(ax)) return 0.0;
    if (ax < 0x1.0p-27) return 1.0;
    if (ax <= 10.0) return jlibc_j0_series(ax);
    if (ax >= 14.0) return jlibc_j0_hankel(ax);
    double w = jlibc_blend_weight(ax);
    return (1.0 - w) * jlibc_j0_series(ax) + w * jlibc_j0_hankel(ax);
}

double j1(double x) {
    if (isnan(x)) return x + x;
    double ax = jlibc_fabs_f64(x);
    if (isinf(ax)) return jlibc_copysign_f64(0.0, x);
    if (ax < 0x1.0p-27) return 0.5 * x;

    double res;
    if (ax <= 10.0) {
        res = jlibc_j1_series_unit(ax);
    } else if (ax >= 14.0) {
        res = jlibc_j1_hankel(ax);
    } else {
        double w = jlibc_blend_weight(ax);
        res = (1.0 - w) * jlibc_j1_series_unit(ax) + w * jlibc_j1_hankel(ax);
    }
    return jlibc_copysign_f64(res, x);
}

double jn(int n, double x) {
    if (isnan(x)) return x + x;

    int sign = 1;
    if (n < 0) {
        n = -n;
        if (n & 1) sign = -1;
    }
    if (n == 0) return j0(x);
    if (n == 1) return (sign > 0) ? j1(x) : -j1(x);

    if (x < 0.0) {
        x = -x;
        if (n & 1) sign = -sign;
    }
    if (x == 0.0 || isinf(x)) return 0.0;

    double res;
    if ((double)n <= x) {
        double b0 = j0(x);
        double b1 = j1(x);
        double b2 = 0.0;
        for (int i = 1; i < n; ++i) {
            b2 = (2.0 * (double)i / x) * b1 - b0;
            b0 = b1;
            b1 = b2;
        }
        res = b1;
    } else {
        int    m      = 2 * ((n + (int)jlibc_sqrt_pos(40.0 * (double)n)) / 2 + 2);
        double bj_p   = 0.0;
        double bj     = 1.0;
        double sum    = 0.0;
        double target = 0.0;

        for (int j = m; j >= 1; --j) {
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

    if (x <= 10.0) return jlibc_y0_series(x);
    if (x >= 14.0) return jlibc_y0_hankel(x);
    double w = jlibc_blend_weight(x);
    return (1.0 - w) * jlibc_y0_series(x) + w * jlibc_y0_hankel(x);
}

double y1(double x) {
    if (isnan(x)) return x + x;
    if (x < 0.0) return jlibc_domain_error(x);
    if (x == 0.0) return jlibc_bessel_pole(-1.0);
    if (isinf(x)) return 0.0;

    if (x <= 10.0) return jlibc_y1_series(x);
    if (x >= 14.0) return jlibc_y1_hankel(x);
    double w = jlibc_blend_weight(x);
    return (1.0 - w) * jlibc_y1_series(x) + w * jlibc_y1_hankel(x);
}

double yn(int n, double x) {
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
    for (int i = 1; i < n; ++i) {
        b2 = (2.0 * (double)i / x) * b1 - b0;
        b0 = b1;
        b1 = b2;
    }
    return (sign > 0) ? b1 : -b1;
}