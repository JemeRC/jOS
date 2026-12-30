// Integer implementation shared by the LP64 and LP64F user ABIs.
#include <jos/soft_float.h>
#include <fenv.h>

typedef uint64_t U64;
typedef struct { int fraction, bias; U64 sign, inf; } Format;
static const Format binary32 = {23, 127, 1ULL << 31, 0x7f800000U};
static const Format binary64 = {52, 1023, 1ULL << 63, 0x7ff0000000000000ULL};

enum { ZERO, FINITE, INF, NAN_VALUE };
typedef struct { U64 sig; int exp, sign, kind; } Number;

// Normalize both formats with the leading one in bit 52.
static Number unpack(Format f, U64 bits) {
    U64 mag = bits & ~f.sign;
    Number n = {0, 0, !!(bits & f.sign), ZERO};
    if (!mag) return n;
    if (mag >= f.inf) {
        n.kind = mag == f.inf ? INF : NAN_VALUE;
        if (mag > f.inf && !(mag & (1ULL << (f.fraction - 1)))) feraiseexcept(FE_INVALID);
        return n;
    }
    int field = (int)(mag >> f.fraction);
    n.kind = FINITE;
    n.exp = (field ? field : 1) - f.bias;
    n.sig = (mag & ((1ULL << f.fraction) - 1)) << (52 - f.fraction);
    if (field) n.sig |= 1ULL << 52;
    while (n.sig < (1ULL << 52)) { n.sig <<= 1; --n.exp; }
    return n;
}

static U64 quiet_nan(Format f, int invalid) {
    if (invalid) feraiseexcept(FE_INVALID);
    return f.inf | (1ULL << (f.fraction - 1));
}

// Preserve a sticky low bit for every discarded nonzero tail.
static U64 jam(U64 v, unsigned shift) {
    if (!shift) return v;
    if (shift >= 64) return v != 0;
    return (v >> shift) | ((v << (64 - shift)) != 0);
}

// Input has three extra rounding bits. Round once, after handling subnormals.
static U64 pack(Format f, int sign, int exp, U64 v) {
    U64 prefix = sign ? f.sign : 0;
    if (!v) return prefix;
    if (v >= (1ULL << 56)) { v = jam(v, 1); ++exp; }
    while (v < (1ULL << 55)) { v <<= 1; --exp; }
    int field = exp + f.bias;
    unsigned shift = 55 - f.fraction;
    if (field <= 0) { shift += 1 - field; field = 1; }
    v = jam(v, shift - 3);
    int tail = v & 7, mode = fegetround();
    int away = mode == (sign ? FE_DOWNWARD : FE_UPWARD);
    U64 sig = v >> 3;
    if (tail && (away || (mode == FE_TONEAREST && (tail > 4 || (tail == 4 && (sig & 1)))))) ++sig;
    if (sig == (2ULL << f.fraction)) { sig >>= 1; ++field; }
    if (field > 2 * f.bias) {
        feraiseexcept(FE_OVERFLOW | FE_INEXACT);
        return prefix | (away || mode == FE_TONEAREST ? f.inf : f.inf - 1);
    }
    if (tail) feraiseexcept(FE_INEXACT | (sig < (1ULL << f.fraction) ? FE_UNDERFLOW : 0));
    return prefix | (((U64)(field - 1) << f.fraction) + sig);
}

static U64 add(Format f, U64 x, U64 y) {
    Number a = unpack(f, x), b = unpack(f, y);
    if (a.kind == NAN_VALUE || b.kind == NAN_VALUE) return quiet_nan(f, 0);
    if (a.kind == INF && b.kind == INF && a.sign != b.sign) return quiet_nan(f, 1);
    if (a.kind == INF || b.kind == INF) return a.kind == INF ? x : y;
    if ((x ^ y) == f.sign) return fegetround() == FE_DOWNWARD ? f.sign : 0;
    if (!a.sig || !b.sig) return a.sig ? x : y;
    if ((x & ~f.sign) < (y & ~f.sign)) { Number tmp = a; a = b; b = tmp; }
    U64 hi = a.sig << 3, lo = jam(b.sig << 3, a.exp - b.exp);
    return pack(f, a.sign, a.exp, a.sign == b.sign ? hi + lo : hi - lo);
}

static U64 multiply(Format f, U64 x, U64 y) {
    Number a = unpack(f, x), b = unpack(f, y);
    U64 sign = (x ^ y) & f.sign;
    if (a.kind == NAN_VALUE || b.kind == NAN_VALUE) return quiet_nan(f, 0);
    if (a.kind == INF || b.kind == INF) {
        if (a.kind == ZERO || b.kind == ZERO) return quiet_nan(f, 1);
        return sign | f.inf;
    }
    if (!a.sig || !b.sig) return sign;
    unsigned __int128 product = (unsigned __int128)a.sig * b.sig;
    U64 sig = (U64)(product >> 49) | (((U64)product & ((1ULL << 49) - 1)) != 0);
    return pack(f, !!sign, a.exp + b.exp, sig);
}

static U64 divide(Format f, U64 x, U64 y) {
    Number a = unpack(f, x), b = unpack(f, y);
    U64 sign = (x ^ y) & f.sign;
    if (a.kind == NAN_VALUE || b.kind == NAN_VALUE) return quiet_nan(f, 0);
    if (a.kind == b.kind && a.kind != FINITE) return quiet_nan(f, 1);
    if (a.kind == INF) return sign | f.inf;
    if (b.kind == INF || a.kind == ZERO) return sign;
    if (b.kind == ZERO) { feraiseexcept(FE_DIVBYZERO); return sign | f.inf; }
    int exp = a.exp - b.exp;
    U64 rem = a.sig, q = 0;
    if (rem < b.sig) { rem <<= 1; --exp; }
    for (int i = 0; i < 56; ++i) {
        q <<= 1;
        if (rem >= b.sig) { rem -= b.sig; ++q; }
        rem <<= 1;
    }
    return pack(f, !!sign, exp, q | (rem != 0));
}

static U64 root(Format f, U64 x) {
    Number a = unpack(f, x);
    if (a.kind == NAN_VALUE) return quiet_nan(f, 0);
    if (a.kind == ZERO) return x;
    if (a.sign) return quiet_nan(f, 1);
    if (a.kind == INF) return x;
    if (a.exp % 2) { a.sig <<= 1; --a.exp; }
    // Consume two radicand bits per result bit, including guard bits.
    U64 rem = 0, q = 0;
    for (int i = 0; i < 56; ++i) {
        rem = (rem << 2) | ((a.sig >> 52) & 3);
        a.sig <<= 2;
        U64 trial = (q << 2) | 1;
        q <<= 1;
        if (rem >= trial) { rem -= trial; ++q; }
    }
    return pack(f, 0, a.exp / 2, q | (rem != 0));
}

uint32_t jos_add32(uint32_t x, uint32_t y) { return add(binary32, x, y); }
uint32_t jos_sub32(uint32_t x, uint32_t y) { return add(binary32, x, y ^ binary32.sign); }
uint32_t jos_mul32(uint32_t x, uint32_t y) { return multiply(binary32, x, y); }
uint32_t jos_div32(uint32_t x, uint32_t y) { return divide(binary32, x, y); }
uint32_t jos_sqrt32(uint32_t x) { return root(binary32, x); }
U64 jos_add64(U64 x, U64 y) { return add(binary64, x, y); }
U64 jos_sub64(U64 x, U64 y) { return add(binary64, x, y ^ binary64.sign); }
U64 jos_mul64(U64 x, U64 y) { return multiply(binary64, x, y); }
U64 jos_div64(U64 x, U64 y) { return divide(binary64, x, y); }
U64 jos_sqrt64(U64 x) { return root(binary64, x); }

#if (defined(__riscv) && (!defined(__riscv_flen) || __riscv_flen < 64)) || defined(JOS_TEST_SOFT_ABI)
// Compiler runtime entry points. LP64F passes floats in FP registers and
// doubles in integer registers. Let the compiler implement that convention.
typedef union { float value; uint32_t bits; } F32;
typedef union { double value; U64 bits; } F64;

static U64 convert(Format dst, Format src, U64 x) {
    Number a = unpack(src, x);
    if (a.kind == NAN_VALUE) return quiet_nan(dst, 0);
    if (a.kind == INF) return (a.sign ? dst.sign : 0) | dst.inf;
    return pack(dst, a.sign, a.exp, a.sig << 3);
}

double __extendsfdf2(float x) {
    return (F64){.bits = convert(binary64, binary32, (F32){x}.bits)}.value;
}
float __truncdfsf2(double x) {
    return (F32){.bits = convert(binary32, binary64, (F64){x}.bits)}.value;
}

static int compare(Format f, U64 x, U64 y, int unordered) {
    Number a = unpack(f, x), b = unpack(f, y);
    if (a.kind == NAN_VALUE || b.kind == NAN_VALUE) {
        if (unordered) feraiseexcept(FE_INVALID);
        return unordered ? unordered : 2;
    }
    if (x == y || (a.kind == ZERO && b.kind == ZERO)) return 0;
    if (a.sign != b.sign) return a.sign ? -1 : 1;
    return ((x < y) != a.sign) ? -1 : 1;
}

static U64 from_integer(Format f, U64 value, int negative) {
    U64 magnitude = negative ? 0 - value : value;
    int exp = 55;
    while (magnitude >= (1ULL << 56)) {
        magnitude = jam(magnitude, 1);
        ++exp;
    }
    return pack(f, negative, exp, magnitude);
}

static U64 to_integer(Format f, U64 x, int width, int is_signed) {
    Number a = unpack(f, x);
    if (a.kind == ZERO) return 0;
    U64 max = (~0ULL) >> (64 - width + is_signed);
    int negative = a.sign && a.kind != NAN_VALUE;
    U64 limit = negative ? (is_signed ? max + 1 : 0) : max;
    U64 mag = 0;
    if (a.kind == FINITE && a.exp < 64) {
        if (a.exp >= 52) mag = a.sig << (a.exp - 52);
        else if (a.exp >= 0) mag = a.sig >> (52 - a.exp);
        if (mag <= limit) {
            if (a.exp < 0 || (a.exp < 52 && (mag << (52 - a.exp)) != a.sig))
                feraiseexcept(FE_INEXACT);
            return negative ? 0 - mag : mag;
        }
    }
    feraiseexcept(FE_INVALID);
    return negative ? 0 - limit : limit;
}

// Generate only the precision missing from the ISA.
#define BITS(U, x) ((U){.value = (x)}.bits)
#define VALUE(U, x) ((U){.bits = (x)}.value)
#define RUNTIME(T, U, P, F, N) \
T __add##P##3(T x, T y) { return VALUE(U, jos_add##N(BITS(U, x), BITS(U, y))); } \
T __sub##P##3(T x, T y) { return VALUE(U, jos_sub##N(BITS(U, x), BITS(U, y))); } \
T __mul##P##3(T x, T y) { return VALUE(U, jos_mul##N(BITS(U, x), BITS(U, y))); } \
T __div##P##3(T x, T y) { return VALUE(U, jos_div##N(BITS(U, x), BITS(U, y))); } \
T __neg##P##2(T x) { return VALUE(U, BITS(U, x) ^ F.sign); } \
int __eq##P##2(T x, T y) { return compare(F, BITS(U, x), BITS(U, y), 0); } \
int __ne##P##2(T x, T y) { return __eq##P##2(x, y); } \
int __unord##P##2(T x, T y) { return __eq##P##2(x, y) == 2; } \
int __le##P##2(T x, T y) { return compare(F, BITS(U, x), BITS(U, y), 1); } \
int __lt##P##2(T x, T y) { return __le##P##2(x, y); } \
int __ge##P##2(T x, T y) { return compare(F, BITS(U, x), BITS(U, y), -1); } \
int __gt##P##2(T x, T y) { return __ge##P##2(x, y); } \
T __floatsi##P(int x) { return VALUE(U, from_integer(F, x, x < 0)); } \
T __floatdi##P(int64_t x) { return VALUE(U, from_integer(F, x, x < 0)); } \
T __floatunsi##P(unsigned x) { return VALUE(U, from_integer(F, x, 0)); } \
T __floatundi##P(U64 x) { return VALUE(U, from_integer(F, x, 0)); } \
int __fix##P##si(T x) { return (int)to_integer(F, BITS(U, x), 32, 1); } \
int64_t __fix##P##di(T x) { return (int64_t)to_integer(F, BITS(U, x), 64, 1); } \
unsigned __fixuns##P##si(T x) { return (unsigned)to_integer(F, BITS(U, x), 32, 0); } \
U64 __fixuns##P##di(T x) { return to_integer(F, BITS(U, x), 64, 0); }

RUNTIME(double, F64, df, binary64, 64)
#if !defined(__riscv_flen) || defined(JOS_TEST_SOFT_ABI)
RUNTIME(float, F32, sf, binary32, 32)
#endif
#endif
