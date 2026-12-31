// File: ./jLibC/include/float.h
// ==============================================================================
// jLibC Floating-Point Characteristics Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines ISO C11/C17 floating-point limits and precision macros
//              derived from GCC and Clang built-in definitions.
// ==============================================================================

#ifndef JOS_JLIBC_FLOAT_H
#define JOS_JLIBC_FLOAT_H

// ==============================================================================
// 0. RADIX, ROUNDING & EVALUATION CHARACTERISTICS
// ==============================================================================

// Base (radix) of exponent representation.
#define FLT_RADIX        __FLT_RADIX__

// Hardware encoding differs by architecture. Report the C value at runtime.
#ifdef __cplusplus
extern "C"
#endif
int __jlibc_flt_rounds(void);
#define FLT_ROUNDS       (__jlibc_flt_rounds())

// Expression evaluation format (C99).
#ifdef __FLT_EVAL_METHOD__
    #define FLT_EVAL_METHOD __FLT_EVAL_METHOD__
#else
    #define FLT_EVAL_METHOD 0
#endif

// Subnormal support indicators (C11).
#if defined(__FLT_HAS_SUBNORM__)
    #define FLT_HAS_SUBNORM  __FLT_HAS_SUBNORM__
#elif defined(__FLT_HAS_DENORM__)
    #define FLT_HAS_SUBNORM  __FLT_HAS_DENORM__
#endif

#if defined(__DBL_HAS_SUBNORM__)
    #define DBL_HAS_SUBNORM  __DBL_HAS_SUBNORM__
#elif defined(__DBL_HAS_DENORM__)
    #define DBL_HAS_SUBNORM  __DBL_HAS_DENORM__
#endif

#if defined(__LDBL_HAS_SUBNORM__)
    #define LDBL_HAS_SUBNORM __LDBL_HAS_SUBNORM__
#elif defined(__LDBL_HAS_DENORM__)
    #define LDBL_HAS_SUBNORM __LDBL_HAS_DENORM__
#endif


// ==============================================================================
// 1. PRECISION & DECIMAL DIGITS
// ==============================================================================

// Number of base-FLT_RADIX digits in the significand (mantissa).
#define FLT_MANT_DIG     __FLT_MANT_DIG__
#define DBL_MANT_DIG     __DBL_MANT_DIG__
#define LDBL_MANT_DIG    __LDBL_MANT_DIG__

// Decimal digits required for exact round-trip conversion (C11).
#ifdef __FLT_DECIMAL_DIG__
    #define FLT_DECIMAL_DIG  __FLT_DECIMAL_DIG__
#endif
#ifdef __DBL_DECIMAL_DIG__
    #define DBL_DECIMAL_DIG  __DBL_DECIMAL_DIG__
#endif
#if defined(__LDBL_DECIMAL_DIG__)
    #define LDBL_DECIMAL_DIG __LDBL_DECIMAL_DIG__
#elif defined(__DECIMAL_DIG__)
    #define LDBL_DECIMAL_DIG __DECIMAL_DIG__
#endif

// Widest decimal digits needed for exact round-trip conversion (C99).
#if defined(__DECIMAL_DIG__)
    #define DECIMAL_DIG      __DECIMAL_DIG__
#elif defined(LDBL_DECIMAL_DIG)
    #define DECIMAL_DIG      LDBL_DECIMAL_DIG
#endif

// Decimal digits preserved without loss of precision across conversions.
#define FLT_DIG          __FLT_DIG__
#define DBL_DIG          __DBL_DIG__
#define LDBL_DIG         __LDBL_DIG__


// ==============================================================================
// 2. EXPONENT RANGES
// ==============================================================================

// Minimum negative integer exponent (base FLT_RADIX and base 10).
#define FLT_MIN_EXP      __FLT_MIN_EXP__
#define DBL_MIN_EXP      __DBL_MIN_EXP__
#define LDBL_MIN_EXP     __LDBL_MIN_EXP__

#define FLT_MIN_10_EXP   __FLT_MIN_10_EXP__
#define DBL_MIN_10_EXP   __DBL_MIN_10_EXP__
#define LDBL_MIN_10_EXP  __LDBL_MIN_10_EXP__

// Maximum positive integer exponent (base FLT_RADIX and base 10).
#define FLT_MAX_EXP      __FLT_MAX_EXP__
#define DBL_MAX_EXP      __DBL_MAX_EXP__
#define LDBL_MAX_EXP     __LDBL_MAX_EXP__

#define FLT_MAX_10_EXP   __FLT_MAX_10_EXP__
#define DBL_MAX_10_EXP   __DBL_MAX_10_EXP__
#define LDBL_MAX_10_EXP  __LDBL_MAX_10_EXP__


// ==============================================================================
// 3. EXTREME VALUES & MACHINE EPSILON
// ==============================================================================

// Maximum representable finite floating-point value.
#define FLT_MAX          __FLT_MAX__
#define DBL_MAX          __DBL_MAX__
#define LDBL_MAX         __LDBL_MAX__

// Difference between 1 and the least representable value greater than 1.
#define FLT_EPSILON      __FLT_EPSILON__
#define DBL_EPSILON      __DBL_EPSILON__
#define LDBL_EPSILON     __LDBL_EPSILON__

// Minimum normalized positive floating-point value.
#define FLT_MIN          __FLT_MIN__
#define DBL_MIN          __DBL_MIN__
#define LDBL_MIN         __LDBL_MIN__

// Minimum positive floating-point value (subnormal if supported, C11).
#if defined(__FLT_TRUE_MIN__)
    #define FLT_TRUE_MIN  __FLT_TRUE_MIN__
#elif defined(__FLT_DENORM_MIN__)
    #define FLT_TRUE_MIN  __FLT_DENORM_MIN__
#endif

#if defined(__DBL_TRUE_MIN__)
    #define DBL_TRUE_MIN  __DBL_TRUE_MIN__
#elif defined(__DBL_DENORM_MIN__)
    #define DBL_TRUE_MIN  __DBL_DENORM_MIN__
#endif

#if defined(__LDBL_TRUE_MIN__)
    #define LDBL_TRUE_MIN __LDBL_TRUE_MIN__
#elif defined(__LDBL_DENORM_MIN__)
    #define LDBL_TRUE_MIN __LDBL_DENORM_MIN__
#endif

#endif
