// File: ./jLibC/src/math/math_trig.c
// ==============================================================================
// jLibC Trigonometric Functions Implementation (math.h Section 2)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements sin, cos, tan, asin, acos, atan, and atan2 (double,
//              float, and long double variants) with Cody-Waite reduction for
//              medium arguments and a Payne-Hanek / fdlibm-style reduction
//              using a high-precision 2/pi table and 64-bit fixed-point
//              accumulation for large finite IEEE 754 doubles.
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 0. PAYNE-HANEK / FDLIBM-STYLE RANGE REDUCTION (|x| > 2^19 * pi/2)
// ==============================================================================

// 32-bit big-endian fractional words of 2 / pi (2^-32 * word[k]).
static const uint32_t JLIBC_TWO_OVER_PI[40] = {
    0xA2F9836EU, 0x4E441529U, 0xFC2757D1U, 0xF534DDC0U, 0xDB629599U, 0x3C439041U,
    0xFE5163ABU, 0xDEBBC561U, 0xB7246E3AU, 0x424DD2E0U, 0x06492EEAU, 0x09D1921CU,
    0xFE1DEB1CU, 0xB129A73EU, 0xE88235F5U, 0x2EBB4484U, 0xE99C7026U, 0xB45F7E41U,
    0x3991D639U, 0x835339F4U, 0x9C845F8BU, 0xBDF9283BU, 0x1FF897FFU, 0xDE05980FU,
    0xEF2F118BU, 0x5A0A6D1FU, 0x6D367ECFU, 0x27CB09B7U, 0x4F463F66U, 0x9E5FEA2DU,
    0x7527BAC7U, 0xEBE5F17BU, 0x3D0739F7U, 0x8A5292EAU, 0x6BFB5FB1U, 0x1F8D5D08U,
    0x56033046U, 0xFC7B6BABU, 0xF0CFBC20U, 0x9AF4361DU,
};

// Read 32 consecutive bits from a little-endian product.
static uint32_t product_word(const uint32_t* words, unsigned bit) {
    unsigned i = bit / 32;
    uint64_t pair = words[i] | ((uint64_t)words[i + 1] << 32);
    return (uint32_t)(pair >> (bit % 32));
}

// Multiply the 53-bit significand by floor((2/pi) * 2^1280). Even at
// DBL_MAX the omitted tail contributes less than 2^-256 to the quotient.
static int jlibc_rem_pio2_large(double x, double* y_hi, double* y_lo) {
    uint64_t u = jlibc_f64_to_u64(jlibc_fabs_f64(x));
    uint64_t mant = (u & 0x000FFFFFFFFFFFFFULL) | (1ULL << 52);
    unsigned point = 1280 + 52 + 1023 - (unsigned)(u >> 52);
    uint32_t product[42] = {0};
    for (unsigned j = 0; j < 2; ++j) {
        uint64_t m = (uint32_t)(mant >> (32 * j));
        uint64_t carry = 0;
        for (unsigned i = 0; i < 40; ++i) {
            uint64_t v = m * JLIBC_TWO_OVER_PI[39 - i] + product[i + j] + carry;
            product[i + j] = (uint32_t)v;
            carry = v >> 32;
        }
        product[40 + j] = (uint32_t)carry;
    }

    // Only the low two integer bits matter. Complement *before* converting
    // to double when rounding up, so a fraction close to 1 retains its tail.
    int quad = (int)(product_word(product, point - 30) >> 30);
    int up = (int)(product_word(product, point - 32) >> 31);
    quad = (quad + up) & 3;
    uint32_t mask = up ? UINT32_MAX : 0;
    double f = 0.0, tail = 0.0;
    for (unsigned k = 6; k > 0; --k) {
        double chunk = (double)(product_word(product, point - 32 * k) ^ mask);
        double err;
        f = jlibc_two_sum(chunk, f * 0x1p-32, &err);
        tail = tail * 0x1p-32 + err;
    }
    f *= 0x1p-32;
    tail *= 0x1p-32;
    double err;
    double hi = jlibc_two_prod(f, JLIBC_PIO2_HI, &err);
    double lo = err + (f * JLIBC_PIO2_LO + tail * JLIBC_PIO2_HI);
    hi = jlibc_two_sum(hi, lo, &lo);
    if (up != !!signbit(x)) {
        hi = -hi;
        lo = -lo;
    }
    *y_hi = hi;
    *y_lo = lo;
    return signbit(x) ? (-quad & 3) : quad;
}

// Reduces any finite x modulo pi/2 into y_hi + y_lo in ~[-pi/4, pi/4].
// Uses 5-term Cody-Waite for |x| <= 2^19 * pi/2, Payne-Hanek otherwise.
static int jlibc_rem_pio2(double x, double* y_hi, double* y_lo) {
    if (jlibc_fabs_f64(x) > 823549.0) {
        return jlibc_rem_pio2_large(x, y_hi, y_lo);
    }

    double  fn = x * JLIBC_INV_PIO2;
    int32_t n  = (int32_t)((fn >= 0.0) ? (fn + 0.5) : (fn - 0.5));
    double  dn = (double)n;

    const double w[5] = {
        dn * JLIBC_PIO2_1,
        dn * JLIBC_PIO2_2,
        dn * JLIBC_PIO2_3,
        dn * JLIBC_PIO2_4,
        dn * JLIBC_PIO2_5
    };

    double r = x;
    double e = 0.0;
    for (int i = 0; i < 5; ++i) {
        double ei;
        r = jlibc_two_sum(r, -w[i], &ei);
        e += ei;
    }
    *y_hi = jlibc_two_sum(r, e, y_lo);
    return (int)((uint32_t)n & 3U);
}


// ==============================================================================
// 1. KERNELS ON [-pi/4, +pi/4]
// ==============================================================================

static double jlibc_k_sin(double x, double y) {
    static const double S1  = -1.0 / 6.0;
    static const double S2  =  1.0 / 120.0;
    static const double S3  = -1.0 / 5040.0;
    static const double S4  =  1.0 / 362880.0;
    static const double S5  = -1.0 / 39916800.0;
    static const double S6  =  1.0 / 6227020800.0;
    static const double S7  = -1.0 / 1307674368000.0;
    static const double S8  =  1.0 / 355687428096000.0;
    static const double S9  = -1.0 / (355687428096000.0 * 342.0);
    static const double S10 =  1.0 / (355687428096000.0 * 342.0 * 420.0);

    double z = x * x;
    double r = z * (S2 + z * (S3 + z * (S4 + z * (S5 + z * (S6 +
               z * (S7 + z * (S8 + z * (S9 + z * S10))))))));
    return x - ((z * (0.5 * y - x * r) - y) - x * z * S1);
}

static double jlibc_k_cos(double x, double y) {
    static const double C1 =  1.0 / 24.0;
    static const double C2 = -1.0 / 720.0;
    static const double C3 =  1.0 / 40320.0;
    static const double C4 = -1.0 / 3628800.0;
    static const double C5 =  1.0 / 479001600.0;
    static const double C6 = -1.0 / 87178291200.0;
    static const double C7 =  1.0 / 20922789888000.0;
    static const double C8 = -1.0 / (20922789888000.0 * 306.0);
    static const double C9 =  1.0 / (20922789888000.0 * 306.0 * 380.0);

    double z  = x * x;
    double r  = z * (C1 + z * (C2 + z * (C3 + z * (C4 + z * (C5 +
                z * (C6 + z * (C7 + z * (C8 + z * C9))))))));
    double hz = 0.5 * z;
    double w  = 1.0 - hz;
    return w + (((1.0 - w) - hz) + (z * r - x * y));
}

// Evaluate x - pi/4 for Bessel functions with one reduction, even when
// the spacing of doubles near x is much larger than the phase offset.
void __jlibc_bessel_phase(double x, double* s, double* c) {
    double hi, lo, err;
    int q = jlibc_rem_pio2(x, &hi, &lo);
    if (hi < 0.0) {
        hi = jlibc_two_sum(hi, JLIBC_PIO4_HI, &err);
        lo += err + JLIBC_PIO4_LO;
        q = (q + 3) & 3;
    } else {
        hi = jlibc_two_sum(hi, -JLIBC_PIO4_HI, &err);
        lo += err - JLIBC_PIO4_LO;
    }
    hi = jlibc_two_sum(hi, lo, &lo);
    double a = jlibc_k_sin(hi, lo), b = jlibc_k_cos(hi, lo);
    *s = (q & 1) ? b : a;
    *c = (q & 1) ? -a : b;
    if (q & 2) {
        *s = -*s;
        *c = -*c;
    }
}

static double jlibc_atan_unit(double t) {
    if (t < 0x1.0p-27) {
        return t;
    }

    int k = 0;
    while (t > 0.0625) {
        t = t / (1.0 + jlibc_sqrt_pos(1.0 + t * t));
        ++k;
    }

    double z = t * t;
    double p = z * (-1.0 / 3.0 + z * (1.0 / 5.0 + z * (-1.0 / 7.0 +
               z * (1.0 / 9.0 + z * (-1.0 / 11.0 + z * (1.0 / 13.0 +
               z * (-1.0 / 15.0 + z * (1.0 / 17.0))))))));
    double r = t + t * p;
    return r * (double)(1U << k);
}


// ==============================================================================
// 2. COSINE, SINE & TANGENT
// ==============================================================================

double cos(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_domain_error(x);
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-27) {
        return 1.0;
    }
    if (ax <= JLIBC_PIO4_HI) {
        return jlibc_k_cos(x, 0.0);
    }

    double y_hi, y_lo;
    switch (jlibc_rem_pio2(x, &y_hi, &y_lo)) {
        case 0:  return  jlibc_k_cos(y_hi, y_lo);
        case 1:  return -jlibc_k_sin(y_hi, y_lo);
        case 2:  return -jlibc_k_cos(y_hi, y_lo);
        default: return  jlibc_k_sin(y_hi, y_lo);
    }
}

float cosf(float x) {
    return (float)cos((double)x);
}

long double cosl(long double x) {
    return (long double)cos((double)x);
}

double sin(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_domain_error(x);
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-27) {
        return x;
    }
    if (ax <= JLIBC_PIO4_HI) {
        return jlibc_k_sin(x, 0.0);
    }

    double y_hi, y_lo;
    switch (jlibc_rem_pio2(x, &y_hi, &y_lo)) {
        case 0:  return  jlibc_k_sin(y_hi, y_lo);
        case 1:  return  jlibc_k_cos(y_hi, y_lo);
        case 2:  return -jlibc_k_sin(y_hi, y_lo);
        default: return -jlibc_k_cos(y_hi, y_lo);
    }
}

float sinf(float x) {
    return (float)sin((double)x);
}

long double sinl(long double x) {
    return (long double)sin((double)x);
}

double tan(double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (isinf(x)) {
        return jlibc_domain_error(x);
    }
    double ax = jlibc_fabs_f64(x);
    if (ax < 0x1.0p-27) {
        return x;
    }
    if (ax <= JLIBC_PIO4_HI) {
        return jlibc_k_sin(x, 0.0) / jlibc_k_cos(x, 0.0);
    }

    double y_hi, y_lo;
    int quad = jlibc_rem_pio2(x, &y_hi, &y_lo);
    double s = jlibc_k_sin(y_hi, y_lo);
    double c = jlibc_k_cos(y_hi, y_lo);
    return (quad & 1) ? (-c / s) : (s / c);
}

float tanf(float x) {
    return (float)tan((double)x);
}

long double tanl(long double x) {
    return (long double)tan((double)x);
}


// ==============================================================================
// 3. INVERSE TRIGONOMETRIC FUNCTIONS
// ==============================================================================

double atan(double x) {
    if (isnan(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (ax == 0.0) {
        return x;
    }
    if (isinf(x)) {
        return jlibc_copysign_f64(JLIBC_PIO2_HI, x);
    }

    double res;
    if (ax > 1.0) {
        double t = 1.0 / ax;
        res = JLIBC_PIO2_HI - (jlibc_atan_unit(t) - JLIBC_PIO2_LO);
    } else {
        res = jlibc_atan_unit(ax);
    }
    return jlibc_copysign_f64(res, x);
}

float atanf(float x) {
    return (float)atan((double)x);
}

long double atanl(long double x) {
    return (long double)atan((double)x);
}

double atan2(double y, double x) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }

    int sy = signbit(y);
    int sx = signbit(x);

    if (y == 0.0) {
        return sx ? (sy ? -JLIBC_PI_HI : JLIBC_PI_HI) : y;
    }
    if (x == 0.0) {
        return sy ? -JLIBC_PIO2_HI : JLIBC_PIO2_HI;
    }
    if (isinf(y)) {
        if (isinf(x)) {
            double mag = sx ? JLIBC_3PIO4_HI : JLIBC_PIO4_HI;
            return sy ? -mag : mag;
        }
        return sy ? -JLIBC_PIO2_HI : JLIBC_PIO2_HI;
    }
    if (isinf(x)) {
        return sx ? (sy ? -JLIBC_PI_HI : JLIBC_PI_HI)
                  : jlibc_copysign_f64(0.0, y);
    }

    double ay = jlibc_fabs_f64(y);
    double ax = jlibc_fabs_f64(x);
    double z;
    if (ay == ax) {
        z = JLIBC_PIO4_HI;
    } else if (ay > ax) {
        z = JLIBC_PIO2_HI - (jlibc_atan_unit(ax / ay) - JLIBC_PIO2_LO);
    } else {
        z = jlibc_atan_unit(ay / ax);
    }

    if (sx) {
        z = JLIBC_PI_HI - (z - JLIBC_PI_LO);
    }
    return sy ? -z : z;
}

float atan2f(float y, float x) {
    return (float)atan2((double)y, (double)x);
}

long double atan2l(long double y, long double x) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (y == 0.0L || x == 0.0L || isinf(y) || isinf(x)) {
        int sy = signbit(y);
        int sx = signbit(x);
        if (y == 0.0L) {
            return sx ? (sy ? -(long double)JLIBC_PI_HI : (long double)JLIBC_PI_HI) : y;
        }
        if (x == 0.0L) {
            return sy ? -(long double)JLIBC_PIO2_HI : (long double)JLIBC_PIO2_HI;
        }
        if (isinf(y)) {
            if (isinf(x)) {
                long double mag = sx ? (long double)JLIBC_3PIO4_HI : (long double)JLIBC_PIO4_HI;
                return sy ? -mag : mag;
            }
            return sy ? -(long double)JLIBC_PIO2_HI : (long double)JLIBC_PIO2_HI;
        }
        return sx ? (sy ? -(long double)JLIBC_PI_HI : (long double)JLIBC_PI_HI)
                  : (sy ? -0.0L : 0.0L);
    }
    return (long double)atan2((double)y, (double)x);
}

double asin(double x) {
    if (isnan(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (ax > 1.0) {
        return jlibc_domain_error(x);
    }
    if (ax < 0x1.0p-27) {
        return x;
    }
    if (ax == 1.0) {
        return jlibc_copysign_f64(JLIBC_PIO2_HI, x);
    }

    double res;
    if (ax <= 0.5) {
        res = jlibc_atan_unit(ax / jlibc_sqrt_pos(1.0 - ax * ax));
    } else {
        double u = jlibc_sqrt_pos((1.0 - ax) / (1.0 + ax));
        res = JLIBC_PIO2_HI - (2.0 * jlibc_atan_unit(u) - JLIBC_PIO2_LO);
    }
    return jlibc_copysign_f64(res, x);
}

float asinf(float x) {
    return (float)asin((double)x);
}

long double asinl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x > 1.0L || x < -1.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    return (long double)asin((double)x);
}

double acos(double x) {
    if (isnan(x)) {
        return x + x;
    }
    double ax = jlibc_fabs_f64(x);
    if (ax > 1.0) {
        return jlibc_domain_error(x);
    }
    if (x == 1.0) {
        return 0.0;
    }
    if (x == -1.0) {
        return JLIBC_PI_HI;
    }
    if (ax < 0x1.0p-27) {
        return JLIBC_PIO2_HI - (x - JLIBC_PIO2_LO);
    }

    if (x >= 0.5) {
        double u = jlibc_sqrt_pos((1.0 - x) / (1.0 + x));
        return 2.0 * jlibc_atan_unit(u);
    }
    if (x <= -0.5) {
        double u = jlibc_sqrt_pos((1.0 + x) / (1.0 - x));
        return JLIBC_PI_HI - (2.0 * jlibc_atan_unit(u) - JLIBC_PI_LO);
    }
    double s = jlibc_atan_unit(ax / jlibc_sqrt_pos(1.0 - ax * ax));
    if (signbit(x)) {
        s = -s;
    }
    return JLIBC_PIO2_HI - (s - JLIBC_PIO2_LO);
}

float acosf(float x) {
    return (float)acos((double)x);
}

long double acosl(long double x) {
    if (isnan(x)) {
        return x + x;
    }
    if (x > 1.0L || x < -1.0L) {
        errno = EDOM;
        return (x - x) / (x - x);
    }
    return (long double)acos((double)x);
}
