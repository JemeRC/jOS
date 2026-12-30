// File: ./jLibC/src/math/math_manip.c
// ==============================================================================
// jLibC Floating-Point Manipulation Functions (math.h Section 9)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements copysign, nan, nextafter, and nexttoward (double,
//              float, and long double variants) per ISO C11/C17 using direct
//              IEEE 754 bit manipulation.
// ==============================================================================

#include "math_internal.h"

// ==============================================================================
// 0. INTERNAL BIT-CASTING & HELPERS
// ==============================================================================

// Parses an optional non-negative decimal/hex n-char-sequence payload for nan().
// Returns 0 if tagp is NULL, empty, or contains non-identifier characters.
static uint64_t jlibc_parse_nan_payload(const char* tagp) {
    if (tagp == 0 || *tagp == '\0') {
        return 0ULL;
    }

    uint64_t val  = 0ULL;
    int      base = 10;
    if (tagp[0] == '0' && (tagp[1] == 'x' || tagp[1] == 'X')) {
        base = 16;
        tagp += 2;
    }

    while (*tagp != '\0') {
        char c = *tagp++;
        uint64_t digit;
        if (c >= '0' && c <= '9') {
            digit = (uint64_t)(c - '0');
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = (uint64_t)(c - 'a' + 10);
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = (uint64_t)(c - 'A' + 10);
        } else {
            return 0ULL;
        }
        val = val * (uint64_t)base + digit;
    }
    return val;
}


// ==============================================================================
// 1. COPY SIGN (copysign)
// ==============================================================================

double copysign(double x, double y) {
    return jlibc_copysign_f64(x, y);
}

float copysignf(float x, float y) {
    uint32_t mag = jlibc_f32_to_u32(x) & 0x7FFFFFFFU;
    uint32_t sgn = jlibc_f32_to_u32(y) & 0x80000000U;
    return jlibc_u32_to_f32(mag | sgn);
}

long double copysignl(long double x, long double y) {
    if (isnan(x)) {
        return signbit(y) ? -x : x;
    }
    int sy = signbit(y);
    int sx = signbit(x);
    return (sx != sy) ? -x : x;
}


// ==============================================================================
// 2. QUIET NaN WITH PAYLOAD (nan)
// ==============================================================================

double nan(const char* tagp) {
    uint64_t payload = jlibc_parse_nan_payload(tagp) & 0x0007FFFFFFFFFFFFULL;
    // IEEE 754 binary64 quiet NaN: exponent 0x7FF, quiet bit 51 set.
    return jlibc_u64_to_f64(0x7FF8000000000000ULL | payload);
}

float nanf(const char* tagp) {
    uint32_t payload = (uint32_t)(jlibc_parse_nan_payload(tagp) & 0x003FFFFFULL);
    // IEEE 754 binary32 quiet NaN: exponent 0xFF, quiet bit 22 set.
    return jlibc_u32_to_f32(0x7FC00000U | payload);
}

long double nanl(const char* tagp) {
    (void)tagp;
    // Delegates to compiler quiet NaN until native x87/binary128 payload encoding.
    return (long double)__builtin_nanl("");
}


// ==============================================================================
// 3. NEXT REPRESENTABLE VALUE (nextafter, nexttoward)
// ==============================================================================

double nextafter(double x, double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x == y) {
        return y;  // Preserves sign of y when x == y (including +/-0.0).
    }

    uint64_t u = jlibc_f64_to_u64(x);
    if (x == 0.0) {
        // Return smallest subnormal with the sign of y.
        u = (y > 0.0) ? 1ULL : (0x8000000000000001ULL);
        errno = ERANGE;
        return jlibc_u64_to_f64(u);
    }

    if ((x > 0.0) == (y > x)) {
        ++u;  // Move away from zero.
    } else {
        --u;  // Move toward zero.
    }

    uint64_t exp = (u >> 52) & 0x7FFU;
    if (exp == 0x7FFU || exp == 0U) {
        errno = ERANGE;  // Overflow to +/-inf or underflow into subnormal/zero.
    }
    return jlibc_u64_to_f64(u);
}

float nextafterf(float x, float y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x == y) {
        return y;
    }

    uint32_t u = jlibc_f32_to_u32(x);
    if (x == 0.0f) {
        u = (y > 0.0f) ? 1U : 0x80000001U;
        errno = ERANGE;
        return jlibc_u32_to_f32(u);
    }

    if ((x > 0.0f) == (y > x)) {
        ++u;
    } else {
        --u;
    }

    uint32_t exp = (u >> 23) & 0xFFU;
    if (exp == 0xFFU || exp == 0U) {
        errno = ERANGE;
    }
    return jlibc_u32_to_f32(u);
}

long double nextafterl(long double x, long double y) {
    if (isnan(x) || isnan(y)) {
        return x + y;
    }
    if (x == y) {
        return y;
    }
    // Delegates to double until native x87/binary128 kernels are added.
    return (long double)nextafter((double)x, (double)y);
}

double nexttoward(double x, long double y) {
    if (isnan(x) || isnan(y)) {
        return (double)(x + y);
    }
    long double lx = (long double)x;
    if (lx == y) {
        return (double)y;
    }
    // Advance 1 ULP in double toward the exact long double direction y.
    return nextafter(x, (y > lx) ? INFINITY : -INFINITY);
}

float nexttowardf(float x, long double y) {
    if (isnan(x) || isnan(y)) {
        return (float)(x + y);
    }
    long double lx = (long double)x;
    if (lx == y) {
        return (float)y;
    }
    return nextafterf(x, (y > lx) ? INFINITY : -INFINITY);
}

long double nexttowardl(long double x, long double y) {
    return nextafterl(x, y);
}