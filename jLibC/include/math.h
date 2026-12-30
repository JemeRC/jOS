// File: ./jLibC/include/math.h
// ==============================================================================
// jLibC Standard Mathematics Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares all ISO C11/C17 floating-point types, constants,
//              classification and comparison macros, and math routines
//              (double, float, and long double variants), plus POSIX/XSI
//              mathematical constants, signgam, and Bessel functions.
// ==============================================================================

#ifndef JOS_JLIBC_MATH_H
#define JOS_JLIBC_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CONSTANTS, SPECIAL VALUES & FUNDAMENTAL TYPES
// ==============================================================================

// Most efficient floating-point evaluation types per __FLT_EVAL_METHOD__.
#if !defined(__FLT_EVAL_METHOD__) || __FLT_EVAL_METHOD__ == 0
typedef float       float_t;
typedef double      double_t;
#elif __FLT_EVAL_METHOD__ == 1
typedef double      float_t;
typedef double      double_t;
#elif __FLT_EVAL_METHOD__ == 2
typedef long double float_t;
typedef long double double_t;
#else
typedef float       float_t;
typedef double      double_t;
#endif

// Positive overflow sentinels returned by math routines on range errors.
#define HUGE_VAL         (__builtin_huge_val())
#define HUGE_VALF        (__builtin_huge_valf())
#define HUGE_VALL        (__builtin_huge_vall())

// IEEE 754 positive infinity and quiet NaN constant expressions (type float).
#define INFINITY         (__builtin_inff())
#define NAN              (__builtin_nanf(""))

// Category codes returned by fpclassify().
#define FP_NAN           0  // Not-a-Number (quiet or signaling).
#define FP_INFINITE      1  // Positive or negative infinity.
#define FP_ZERO          2  // Positive or negative zero.
#define FP_SUBNORMAL     3  // Denormalized non-zero value.
#define FP_NORMAL        4  // Normal finite non-zero value.

// Defined only when the target hardware provides fast fused multiply-add.
#ifdef __FP_FAST_FMA
#define FP_FAST_FMA      1  // fma() executes at least as fast as mul + add.
#endif
#ifdef __FP_FAST_FMAF
#define FP_FAST_FMAF     1  // fmaf() executes at least as fast as mul + add.
#endif
#ifdef __FP_FAST_FMAL
#define FP_FAST_FMAL     1  // fmal() executes at least as fast as mul + add.
#endif

// Sentinel values returned by ilogb()/ilogbf()/ilogbl() for zero and NaN.
#ifdef __INT_MAX__
#define FP_ILOGB0        (-__INT_MAX__ - 1)
#define FP_ILOGBNAN      (-__INT_MAX__ - 1)
#else
#define FP_ILOGB0        (-2147483647 - 1)
#define FP_ILOGBNAN      (-2147483647 - 1)
#endif

// Error-reporting flags exposed via math_errhandling (ISO C11 7.12).
#define MATH_ERRNO       1  // Errors reported through errno (EDOM / ERANGE).
#define MATH_ERREXCEPT   2  // Errors raised as floating-point exceptions.
#define math_errhandling MATH_ERRNO


// ==============================================================================
// 1. CLASSIFICATION MACROS
// ==============================================================================
// Implemented with explicit compiler builtins so they remain valid under
// -ffreestanding -fno-builtin across float, double, and long double arguments
// and evaluate their operand exactly once.

// Classifies x as FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, or FP_ZERO.
#define fpclassify(x) \
    __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, (x))

// Returns non-zero if x is neither NaN nor infinite.
#define isfinite(x)      __builtin_isfinite(x)

// Returns non-zero if x is positive or negative infinity.
#define isinf(x)         __builtin_isinf(x)

// Returns non-zero if x is a NaN value.
#define isnan(x)         __builtin_isnan(x)

// Returns non-zero if x is finite, non-zero, and not subnormal.
#define isnormal(x)      __builtin_isnormal(x)

// Returns non-zero if the sign bit of x is set (handles -0.0 and -NaN).
#define signbit(x)       __builtin_signbit(x)


// ==============================================================================
// 2. TRIGONOMETRIC FUNCTIONS
// ==============================================================================

// Returns the principal arc cosine of x in [0, pi]. Domain: [-1, 1].
double      acos(double x);
float       acosf(float x);
long double acosl(long double x);

// Returns the principal arc sine of x in [-pi/2, +pi/2]. Domain: [-1, 1].
double      asin(double x);
float       asinf(float x);
long double asinl(long double x);

// Returns the principal arc tangent of x in [-pi/2, +pi/2].
double      atan(double x);
float       atanf(float x);
long double atanl(long double x);

// Returns the angle in [-pi, +pi] for point (x, y) using both argument signs.
double      atan2(double y, double x);
float       atan2f(float y, float x);
long double atan2l(long double y, long double x);

// Returns the cosine of x (x in radians).
double      cos(double x);
float       cosf(float x);
long double cosl(long double x);

// Returns the sine of x (x in radians).
double      sin(double x);
float       sinf(float x);
long double sinl(long double x);

// Returns the tangent of x (x in radians).
double      tan(double x);
float       tanf(float x);
long double tanl(long double x);


// ==============================================================================
// 3. HYPERBOLIC FUNCTIONS
// ==============================================================================

// Returns the non-negative inverse hyperbolic cosine of x. Domain: [1, +inf).
double      acosh(double x);
float       acoshf(float x);
long double acoshl(long double x);

// Returns the inverse hyperbolic sine of x.
double      asinh(double x);
float       asinhf(float x);
long double asinhl(long double x);

// Returns the inverse hyperbolic tangent of x. Domain: (-1, 1).
double      atanh(double x);
float       atanhf(float x);
long double atanhl(long double x);

// Returns the hyperbolic cosine of x.
double      cosh(double x);
float       coshf(float x);
long double coshl(long double x);

// Returns the hyperbolic sine of x.
double      sinh(double x);
float       sinhf(float x);
long double sinhl(long double x);

// Returns the hyperbolic tangent of x.
double      tanh(double x);
float       tanhf(float x);
long double tanhl(long double x);


// ==============================================================================
// 4. EXPONENTIAL & LOGARITHMIC FUNCTIONS
// ==============================================================================

// Returns e raised to the power x. Sets errno = ERANGE on overflow/underflow.
double      exp(double x);
float       expf(float x);
long double expl(long double x);

// Returns 2 raised to the power x.
double      exp2(double x);
float       exp2f(float x);
long double exp2l(long double x);

// Returns exp(x) - 1 with full precision near x = 0.
double      expm1(double x);
float       expm1f(float x);
long double expm1l(long double x);

// Decomposes x into a normalized fraction in [0.5, 1) (returned) and an
// integral power of 2 stored in *exp so that x = frac * 2^(*exp).
double      frexp(double x, int* exp);
float       frexpf(float x, int* exp);
long double frexpl(long double x, int* exp);

// Extracts the unbiased binary exponent of x as a signed int, or FP_ILOGB0 /
// FP_ILOGBNAN / INT_MAX for zero, NaN, and infinity respectively.
int         ilogb(double x);
int         ilogbf(float x);
int         ilogbl(long double x);

// Returns x * 2^exp. Sets errno = ERANGE on overflow or underflow.
double      ldexp(double x, int exp);
float       ldexpf(float x, int exp);
long double ldexpl(long double x, int exp);

// Returns the natural logarithm ln(x). Sets errno = EDOM (x < 0) or ERANGE (0).
double      log(double x);
float       logf(float x);
long double logl(long double x);

// Returns the base-10 logarithm log10(x).
double      log10(double x);
float       log10f(float x);
long double log10l(long double x);

// Returns ln(1 + x) with full precision near x = 0. Domain: (-1, +inf).
double      log1p(double x);
float       log1pf(float x);
long double log1pl(long double x);

// Returns the base-2 logarithm log2(x).
double      log2(double x);
float       log2f(float x);
long double log2l(long double x);

// Extracts the unbiased radix exponent of x as a floating-point value.
double      logb(double x);
float       logbf(float x);
long double logbl(long double x);

// Splits x into fractional (returned) and integral (*iptr) parts, each with
// the same sign as x.
double      modf(double x, double* iptr);
float       modff(float x, float* iptr);
long double modfl(long double x, long double* iptr);

// Efficiently scales x by FLT_RADIX^n (2^n on IEEE 754 binary systems).
double      scalbn(double x, int n);
float       scalbnf(float x, int n);
long double scalbnl(long double x, int n);

// Counterpart of scalbn() accepting a long exponent count.
double      scalbln(double x, long int n);
float       scalblnf(float x, long int n);
long double scalblnl(long double x, long int n);


// ==============================================================================
// 5. POWER & ABSOLUTE-VALUE FUNCTIONS
// ==============================================================================

// Returns the real cube root of x (defined for both positive and negative x).
double      cbrt(double x);
float       cbrtf(float x);
long double cbrtl(long double x);

// Returns the absolute value |x|.
double      fabs(double x);
float       fabsf(float x);
long double fabsl(long double x);

// Returns sqrt(x^2 + y^2) without undue intermediate overflow or underflow.
double      hypot(double x, double y);
float       hypotf(float x, float y);
long double hypotl(long double x, long double y);

// Returns x raised to the power y. Reports domain/pole/range errors per ISO C.
double      pow(double x, double y);
float       powf(float x, float y);
long double powl(long double x, long double y);

// Returns the non-negative square root of x. Sets errno = EDOM for x < 0.
double      sqrt(double x);
float       sqrtf(float x);
long double sqrtl(long double x);


// ==============================================================================
// 6. ERROR & GAMMA FUNCTIONS
// ==============================================================================

// Returns the Gauss error function (2 / sqrt(pi)) * integral_0^x e^(-t^2) dt.
double      erf(double x);
float       erff(float x);
long double erfl(long double x);

// Returns the complementary error function 1.0 - erf(x).
double      erfc(double x);
float       erfcf(float x);
long double erfcl(long double x);

// Returns ln(|Gamma(x)|). Sets POSIX signgam to the sign of Gamma(x).
double      lgamma(double x);
float       lgammaf(float x);
long double lgammal(long double x);

// Returns the gamma function Gamma(x). Reports domain/pole/range errors.
double      tgamma(double x);
float       tgammaf(float x);
long double tgammal(long double x);


// ==============================================================================
// 7. NEAREST-INTEGER FUNCTIONS
// ==============================================================================

// Returns the smallest integral value not less than x (rounds toward +inf).
double      ceil(double x);
float       ceilf(float x);
long double ceill(long double x);

// Returns the largest integral value not greater than x (rounds toward -inf).
double      floor(double x);
float       floorf(float x);
long double floorl(long double x);

// Rounds x to an integral value using the active rounding mode without raising
// the FE_INEXACT floating-point exception.
double      nearbyint(double x);
float       nearbyintf(float x);
long double nearbyintl(long double x);

// Rounds x to an integral value using the active rounding mode (may raise
// FE_INEXACT when the result differs from x).
double      rint(double x);
float       rintf(float x);
long double rintl(long double x);

// Rounds x to long using the active rounding mode; EDOM on overflow or NaN.
long int    lrint(double x);
long int    lrintf(float x);
long int    lrintl(long double x);

// Rounds x to long long using the active rounding mode; EDOM on overflow/NaN.
long long int llrint(double x);
long long int llrintf(float x);
long long int llrintl(long double x);

// Rounds x to the nearest integer, rounding halfway cases away from zero.
double      round(double x);
float       roundf(float x);
long double roundl(long double x);

// Rounds x to long (halfway away from zero); EDOM on overflow or NaN.
long int    lround(double x);
long int    lroundf(float x);
long int    lroundl(long double x);

// Rounds x to long long (halfway away from zero); EDOM on overflow or NaN.
long long int llround(double x);
long long int llroundf(float x);
long long int llroundl(long double x);

// Returns the nearest integral value not larger in magnitude than x (toward 0).
double      trunc(double x);
float       truncf(float x);
long double truncl(long double x);


// ==============================================================================
// 8. REMAINDER FUNCTIONS
// ==============================================================================

// Returns the floating-point remainder of x / y truncated toward zero.
// Sets errno = EDOM and returns NaN if y is 0 or x is infinite.
double      fmod(double x, double y);
float       fmodf(float x, float y);
long double fmodl(long double x, long double y);

// Returns the IEEE 754 remainder x - n*y, where n is x / y rounded to nearest
// integer (ties to even).
double      remainder(double x, double y);
float       remainderf(float x, float y);
long double remainderl(long double x, long double y);

// Computes the same remainder as remainder(x, y) and stores in *quo a value
// having the sign of x / y and congruent modulo 2^k (k >= 3) to the magnitude
// of the integral quotient.
double      remquo(double x, double y, int* quo);
float       remquof(float x, float y, int* quo);
long double remquol(long double x, long double y, int* quo);


// ==============================================================================
// 9. MANIPULATION FUNCTIONS
// ==============================================================================

// Returns a value with the magnitude of x and the sign bit of y.
double      copysign(double x, double y);
float       copysignf(float x, float y);
long double copysignl(long double x, long double y);

// Returns a quiet NaN payload corresponding to tagp (equivalent to strtod("NAN(tagp)")).
double      nan(const char* tagp);
float       nanf(const char* tagp);
long double nanl(const char* tagp);

// Returns the next representable floating-point value after x toward y.
double      nextafter(double x, double y);
float       nextafterf(float x, float y);
long double nextafterl(long double x, long double y);

// Returns the next representable value after x toward y (y is always long double).
double      nexttoward(double x, long double y);
float       nexttowardf(float x, long double y);
long double nexttowardl(long double x, long double y);


// ==============================================================================
// 10. MAXIMUM, MINIMUM & POSITIVE DIFFERENCE FUNCTIONS
// ==============================================================================

// Returns (x - y) if x > y, or +0.0 otherwise (propagates NaN).
double      fdim(double x, double y);
float       fdimf(float x, float y);
long double fdiml(long double x, long double y);

// Returns the larger of x and y (returns the non-NaN operand if one is NaN).
double      fmax(double x, double y);
float       fmaxf(float x, float y);
long double fmaxl(long double x, long double y);

// Returns the smaller of x and y (returns the non-NaN operand if one is NaN).
double      fmin(double x, double y);
float       fminf(float x, float y);
long double fminl(long double x, long double y);


// ==============================================================================
// 11. FLOATING MULTIPLY-ADD
// ==============================================================================

// Computes (x * y) + z with a single rounding (ternary fused multiply-add).
double      fma(double x, double y, double z);
float       fmaf(float x, float y, float z);
long double fmal(long double x, long double y, long double z);


// ==============================================================================
// 12. COMPARISON MACROS
// ==============================================================================
// Quiet (NaN-safe) relational comparisons; return 0 without raising FE_INVALID
// when either operand is NaN, and evaluate each operand exactly once.

// Returns 1 if x > y, 0 otherwise (including when unordered).
#define isgreater(x, y)       __builtin_isgreater((x), (y))

// Returns 1 if x >= y, 0 otherwise (including when unordered).
#define isgreaterequal(x, y)  __builtin_isgreaterequal((x), (y))

// Returns 1 if x < y, 0 otherwise (including when unordered).
#define isless(x, y)          __builtin_isless((x), (y))

// Returns 1 if x <= y, 0 otherwise (including when unordered).
#define islessequal(x, y)     __builtin_islessequal((x), (y))

// Returns 1 if x < y or x > y, 0 otherwise (including when unordered).
#define islessgreater(x, y)   __builtin_islessgreater((x), (y))

// Returns 1 if either x or y is NaN, 0 otherwise.
#define isunordered(x, y)     __builtin_isunordered((x), (y))


// ==============================================================================
// 13. POSIX / XSI EXTENSIONS
// ==============================================================================
// Standard POSIX.1 XSI constants, gamma sign global, and Bessel functions
// (obsolescent gamma() and scalb() removed in POSIX.1-2008 are omitted).

// Common mathematical constants (type double).
#define M_E              2.71828182845904523536  // e
#define M_LOG2E          1.44269504088896340736  // log2(e)
#define M_LOG10E         0.43429448190325182765  // log10(e)
#define M_LN2            0.69314718055994530942  // ln(2)
#define M_LN10           2.30258509299404568402  // ln(10)
#define M_PI             3.14159265358979323846  // pi
#define M_PI_2           1.57079632679489661923  // pi / 2
#define M_PI_4           0.78539816339744830962  // pi / 4
#define M_1_PI           0.31830988618379067154  // 1 / pi
#define M_2_PI           0.63661977236758134308  // 2 / pi
#define M_2_SQRTPI       1.12837916709551257390  // 2 / sqrt(pi)
#define M_SQRT2          1.41421356237309504880  // sqrt(2)
#define M_SQRT1_2        0.70710678118654752440  // 1 / sqrt(2)

// Sign of Gamma(x) (+1 or -1) written by lgamma(), lgammaf(), and lgammal().
extern int signgam;

// Bessel functions of the first kind (orders 0, 1, and n).
double j0(double x);
double j1(double x);
double jn(int n, double x);

// Bessel functions of the second kind (orders 0, 1, and n). Domain: (0, +inf).
double y0(double x);
double y1(double x);
double yn(int n, double x);

#ifdef __cplusplus
}
#endif

#endif