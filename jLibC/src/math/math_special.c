// File: ./jLibC/src/math/math_special.c
// ==============================================================================
// jLibC Error & Gamma Functions Implementation (math.h Section 6)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements erf, erfc, lgamma, and tgamma (double, float, and
//              long double variants) per ISO C11/C17, plus POSIX signgam,
//              using a convergent Taylor series for erf/erfc on |x| <= 1.5,
//              Lentz continued fraction on x > 1.5, and Lanczos (g = 7).
// ==============================================================================

#include "math_internal.h"

int signgam = 1;

#define JLIBC_2_SQRTPI   1.12837916709551257390
#define JLIBC_SQRT_PI    1.77245385090551602730

static int jlibc_is_nonpos_int(double x) {
    if (x > 0.0 || !isfinite(x)) {
        return 0;
    }
    return (floor(x) == x);
}

static double jlibc_lgamma_pos(double x) {
    static const double g = 7.0;
    static const double p[9] = {
         0.99999999999980993227,
         676.52036812188509856701,
        -1259.13921672240287047156,
         771.32342877765307884865,
        -176.61502916214059906584,
         12.50734327868690481446,
        -0.13857109526572011689,
         9.98436957801957085956e-6,
         1.50563273514931155834e-7
    };

    double xm1 = x - 1.0;
    double a   = p[0];
    for (int i = 1; i < 9; ++i) {
        a += p[i] / (xm1 + (double)i);
    }
    double t = xm1 + g + 0.5;
    return 0.91893853320467274178 + (xm1 + 0.5) * log(t) - t + log(a);
}

static double jlibc_erf_series(double x) {
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-28) {
        return JLIBC_2_SQRTPI * x;
    }
    double x2   = -ax * ax;
    double term = 1.0;
    double sum  = 1.0;
    for (int n = 1; n < 80; ++n) {
        term *= x2 / (double)n;
        double add = term / (double)(2 * n + 1);
        sum += add;
        if (jlibc_fabs_f64(add) <= jlibc_fabs_f64(sum) * 0x1.0p-54) {
            break;
        }
    }
    return jlibc_copysign_f64(JLIBC_2_SQRTPI * ax * sum, x);
}

static double jlibc_erfc_cf(double x) {
    double x2 = x * x;
    if (x2 > 750.0) {
        errno = ERANGE;
        return 0.0;
    }

    const double tiny = 1e-300;
    double f = x;
    double C = f;
    double D = 0.0;
    for (int n = 1; n < 160; ++n) {
        double a = 0.5 * (double)n;
        double b = x;
        D = b + a * D;
        if (D == 0.0) {
            D = tiny;
        }
        C = b + a / C;
        if (C == 0.0) {
            C = tiny;
        }
        D = 1.0 / D;
        double delta = C * D;
        f *= delta;
        if (jlibc_fabs_f64(delta - 1.0) <= 0x1.0p-53) {
            break;
        }
    }

    double res = exp(-x2) / (JLIBC_SQRT_PI * f);
    if (res == 0.0) {
        errno = ERANGE;
    }
    return res;
}

double erf(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_copysign_f64(1.0, x);
    }
    double ax = jlibc_fabs_f64(x);
    if (ax >= 6.0) {
        return jlibc_copysign_f64(1.0, x);
    }
    if (ax <= 1.5) {
        return jlibc_erf_series(x);
    }
    double res = 1.0 - jlibc_erfc_cf(ax);
    return jlibc_copysign_f64(res, x);
}

float erff(float x) {
    return (float)erf((double)x);
}

long double erfl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return signbit(x) ? -1.0L : 1.0L;
    }
    return (long double)erf((double)x);
}

double erfc(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0) ? 0.0 : 2.0;
    }
    if (x < -6.0) {
        return 2.0;
    }
    if (x > 27.3) {
        errno = ERANGE;
        return 0.0;
    }
    if (x < 0.0) {
        return 2.0 - erfc(-x);
    }
    if (x <= 1.5) {
        return 1.0 - jlibc_erf_series(x);
    }
    return jlibc_erfc_cf(x);
}

float erfcf(float x) {
    double r = erfc((double)x);
    float  f = (float)r;
    if (isfinite(x) && x > 0.0f && f == 0.0f) {
        errno = ERANGE;
    }
    return f;
}

long double erfcl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return (x > 0.0L) ? 0.0L : 2.0L;
    }
    return (long double)erfc((double)x);
}

double lgamma(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        signgam = 1;
        return INFINITY;
    }
    if (x == 1.0 || x == 2.0) {
        signgam = 1;
        return 0.0;
    }
    if (jlibc_is_nonpos_int(x)) {
        signgam = 1;
        return jlibc_pole_error_f64(1.0);
    }

    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-1022) {
        signgam = (x < 0.0) ? -1 : 1;
        double xn = ax * 0x1.0p+54;
        return -log(xn) + 54.0 * (JLIBC_LN2_HI + JLIBC_LN2_LO);
    }

    double res;
    if (x >= 0.5) {
        signgam = 1;
        res = jlibc_lgamma_pos(x);
    } else {
        double s = sin(M_PI * x);
        if (s == 0.0) {
            signgam = 1;
            return jlibc_pole_error_f64(1.0);
        }
        signgam = (s < 0.0) ? -1 : 1;
        res = log(M_PI / jlibc_fabs_f64(s)) - jlibc_lgamma_pos(1.0 - x);
    }

    if (isinf(res)) {
        return jlibc_range_overflow_f64(1.0);
    }
    return res;
}

float lgammaf(float x) {
    double r = lgamma((double)x);
    float  f = (float)r;
    if (isfinite(x) && isinf(f)) {
        errno = ERANGE;
    }
    return f;
}

long double lgammal(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        signgam = 1;
        return INFINITY;
    }
    return (long double)lgamma((double)x);
}

double tgamma(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0) {
        return jlibc_pole_error_f64(x);
    }
    if (isinf(x)) {
        return (x > 0.0) ? x : jlibc_domain_error(x);
    }
    if (jlibc_is_nonpos_int(x)) {
        return jlibc_domain_error(x);
    }
    if (x > 171.62437695630272) {
        return jlibc_range_overflow_f64(1.0);
    }
    if (x < -184.0) {
        return 0.0;
    }

    double res;
    if (x >= 0.5) {
        res = exp(jlibc_lgamma_pos(x));
    } else {
        double s = sin(M_PI * x);
        if (s == 0.0) {
            return jlibc_domain_error(x);
        }
        res = M_PI / (s * exp(jlibc_lgamma_pos(1.0 - x)));
    }

    if (isinf(res)) {
        return jlibc_range_overflow_f64(res);
    }
    return res;
}

float tgammaf(float x) {
    double r = tgamma((double)x);
    float  f = (float)r;
    if (isfinite(x) && isinf(f) && !jlibc_is_nonpos_int((double)x)) {
        errno = ERANGE;
    }
    return f;
}

long double tgammal(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x == 0.0L) {
        errno = ERANGE;
        volatile long double z = 0.0L;
        return signbit(x) ? (-1.0L / z) : (1.0L / z);
    }
    if (isinf(x)) {
        if (x > 0.0L) {
            return x;
        }
        errno = EDOM;
        return (x - x) / (x - x);
    }
    return (long double)tgamma((double)x);
}