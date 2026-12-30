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
static const uint32_t JLIBC_TWO_OVER_PI[153] = {
    0xA2F9836EU, 0x4E441529U, 0xFC2757D1U, 0xF534DDC0U, 0xDB629599U, 0x3C439041U,
    0xFE5163ABU, 0xDEBBC561U, 0xB7246E3AU, 0x424DD2E0U, 0x06492EEAU, 0x09D1921CU,
    0xFE1DEB1CU, 0xB129A73EU, 0xE88235F5U, 0x2EBB4484U, 0xE99C7026U, 0xB45F7E41U,
    0x3991D639U, 0x835339F4U, 0x9C845F8BU, 0xBDF9283BU, 0x1FF897FFU, 0xDE05980FU,
    0xEF2F118BU, 0x5A0A6D1FU, 0x6D367ECFU, 0x27CB09B7U, 0x4F463F66U, 0x9E5FEA2DU,
    0x7527BAC7U, 0xEBE5F17BU, 0x3D0739F7U, 0x8A5292EAU, 0x6BFB5FB1U, 0x1F8D5D08U,
    0x56033046U, 0xFC7B6BABU, 0xF0CFBC20U, 0x9AF4361DU, 0xA9E39161U, 0x5EE61B08U,
    0x6599855FU, 0x14A06840U, 0x8DFFD880U, 0x4D732731U, 0x06061556U, 0xCA73A8C9U,
    0x60E27BC0U, 0x8C6B47C4U, 0x19C367CDU, 0xDCE8092AU, 0x8359C476U, 0x8B961CA6U,
    0xDDAF44D1U, 0x5719053EU, 0xA5FF0705U, 0x3F7E33E8U, 0x32C2DE4FU, 0x98327DBBU,
    0xC33D26EFU, 0x6BAFAEF2U, 0xFCDDAF9EU, 0x4ED6D593U, 0x568984AEU, 0xAEE9E484U,
    0x6EC4B9FDU, 0x490E7487U, 0x56F104A2U, 0xDD10B561U, 0x2E3A5EF8U, 0x380EE57EU,
    0x1D6C85F3U, 0xC96CED92U, 0x848B7534U, 0x1A7ABD72U, 0x2238A9F1U, 0x58EE5766U,
    0xB7923EB9U, 0xB71442A3U, 0xF9811140U, 0x785B0487U, 0x92FBB90FU, 0x379E77A0U,
    0xF593C27EU, 0xC34EF73AU, 0x60EF442EU, 0x15F6A66CU, 0x5F7C5BDCU, 0xBDF63A09U,
    0x4F4F343EU, 0x626A01AEU, 0x8A955BDDU, 0x9FDA62BBU, 0xA0662D30U, 0x83830361U,
    0xC2F1B4D9U, 0xFA43A851U, 0xFA3E3117U, 0xEAE2636CU, 0x3C814684U, 0x85F7C86EU,
    0xA6F5B676U, 0xB2B229B5U, 0xB2363FBAU, 0x4DC1BD51U, 0x1461E600U, 0x7495FE58U,
    0x6178041AU, 0x2E9C8FA3U, 0x76E4E740U, 0x70F58B30U, 0xE0783A22U, 0xD582E724U,
    0x653CB1CBU, 0xD41A8456U, 0xA6558BDDU, 0xFB8A7E51U, 0x3E00CAAEU, 0x7A94DD16U,
    0x0A87EE22U, 0x8FDA8CA6U, 0x0A1E016AU, 0xEDD08C67U, 0xE14F45D2U, 0x8B660CF0U,
    0xA0396B29U, 0x0B3BDD3AU, 0xAF7A2E16U, 0x45A3B620U, 0x91392957U, 0xE2EDFE38U,
    0xC68152D1U, 0xE9067A67U, 0x7BBF6449U, 0xDFB5AF9AU, 0xC3908D3DU, 0xA8993AD1U,
    0x966465D4U, 0x06CEF737U, 0xC1B707CDU, 0x7226F945U, 0x4B1CD3B7U, 0xAD6BE282U,
    0xC625E703U, 0xBCF7DB6EU, 0x0CBAE4BFU, 0x82CE6B26U, 0x8AEA7681U, 0xF63073A7U,
    0xFEBCF5B1U, 0x257A6DF5U, 0x73651594U
};

// Multiplies |x| by the relevant slice of 2/pi using a 64-bit fixed-point
// accumulator around the binary point, returning quadrant mod 4 and (y_hi, y_lo).
static int jlibc_rem_pio2_large(double x, double* y_hi, double* y_lo) {
    double   ax   = jlibc_fabs_f64(x);
    uint64_t ux   = jlibc_f64_to_u64(ax);
    int      e0   = (int)((ux >> 52) & 0x7FFU) - 1023;
    uint64_t mant = (1ULL << 52) | (ux & 0x000FFFFFFFFFFFFFULL);

    // ax = mant * 2^(e0 - 52). We want the word index jx such that
    // JLIBC_TWO_OVER_PI[jx] aligns near bit 0 of the integer part of ax*(2/pi).
    int jx = (e0 - 24) / 32;
    if (jx < 0) {
        jx = 0;
    }
    if (jx > 144) {
        jx = 144;
    }

    // Accumulate product words in a 64-bit fixed-point window:
    // acc[0] = integer part mod 2^32 (at bit 0 of q),
    // acc[1..5] = fractional 32-bit words (2^-32 .. 2^-160).
    uint64_t acc[6] = { 0ULL, 0ULL, 0ULL, 0ULL, 0ULL, 0ULL };
    uint32_t m0 = (uint32_t)(mant & 0xFFFFFFFFU);
    uint32_t m1 = (uint32_t)(mant >> 32);

    // Base bit position of (JLIBC_TWO_OVER_PI[w] * 2^(-32*(w+1))) * (mant * 2^(e0 - 52))
    // relative to the binary point (bit 0 = integer part).
    int base_exp = e0 - 52 - 32;
    for (int i = 0; i < 9 && (jx + i) < 153; ++i) {
        int w = jx + i;
        uint64_t tw = (uint64_t)JLIBC_TWO_OVER_PI[w];
        if (tw == 0ULL) {
            continue;
        }
        int bit_pos = base_exp - 32 * w;
        int parts[2] = { bit_pos, bit_pos + 32 };
        uint64_t vals[2] = { tw * (uint64_t)m0, tw * (uint64_t)m1 };
        for (int p = 0; p < 2; ++p) {
            uint64_t v = vals[p];
            if (v == 0ULL) {
                continue;
            }
            int bp = parts[p];
            int slot = (-bp) >> 5;
            int shift = (-bp) & 31;
            if (slot >= -1 && slot <= 5) {
                uint64_t hi = v >> shift;
                uint64_t lo = (shift == 0) ? 0ULL : (v << (64 - shift));
                if (slot >= 0 && slot <= 5) {
                    acc[slot] += (hi & 0xFFFFFFFFULL);
                }
                if (slot - 1 >= 0 && slot - 1 <= 5) {
                    acc[slot - 1] += (hi >> 32);
                }
                if (slot + 1 >= 0 && slot + 1 <= 5) {
                    acc[slot + 1] += (lo >> 32);
                }
            }
        }
    }

    // Propagate carries from acc[5] up to acc[0].
    for (int i = 5; i >= 1; --i) {
        acc[i - 1] += acc[i] >> 32;
        acc[i] &= 0xFFFFFFFFULL;
    }
    uint32_t q_int = (uint32_t)(acc[0] & 0xFFFFFFFFULL);
    int quad = (int)(q_int & 3U);

    // Reconstruct fraction in [0, 1).
    double frac = (double)acc[1] * 0x1.0p-32 +
                  (double)acc[2] * 0x1.0p-64 +
                  (double)acc[3] * 0x1.0p-96 +
                  (double)acc[4] * 0x1.0p-128;

    int neg = 0;
    if (frac > 0.5) {
        frac = 1.0 - frac;
        quad = (quad + 1) & 3;
        neg  = 1;
    }

    double p_err;
    double p_hi = jlibc_two_prod(frac, JLIBC_PIO2_HI, &p_err);
    double p_lo = p_err + frac * JLIBC_PIO2_LO;
    double r_hi = jlibc_two_sum(p_hi, p_lo, &p_err);
    double r_lo = p_err;

    if (neg) {
        r_hi = -r_hi;
        r_lo = -r_lo;
    }
    if (signbit(x)) {
        r_hi = -r_hi;
        r_lo = -r_lo;
        quad = (-quad) & 3;
    }
    *y_hi = r_hi;
    *y_lo = r_lo;
    return quad & 3;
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