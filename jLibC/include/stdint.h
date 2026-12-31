// File: ./jLibC/include/stdint.h
// ==============================================================================
// jLibC Integer Types Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines ISO C11/C17 exact-width, minimum-width, fastest
//              minimum-width, pointer-sized, and greatest-width integer types,
//              their limits, and constant suffix macros via compiler built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_STDINT_H
#define JOS_JLIBC_STDINT_H

// ==============================================================================
// 0. INTERNAL TOKEN-PASTING HELPERS
// ==============================================================================

#define _JLIBC_STDINT_GLUE_I(val, sfx) val##sfx
#define _JLIBC_STDINT_GLUE(val, sfx)   _JLIBC_STDINT_GLUE_I(val, sfx)


// ==============================================================================
// 1. EXACT-WIDTH INTEGER TYPES
// ==============================================================================

#ifdef __INT8_TYPE__
typedef __INT8_TYPE__   int8_t;
#endif
#ifdef __INT16_TYPE__
typedef __INT16_TYPE__  int16_t;
#endif
#ifdef __INT32_TYPE__
typedef __INT32_TYPE__  int32_t;
#endif
#ifdef __INT64_TYPE__
typedef __INT64_TYPE__  int64_t;
#endif

#ifdef __UINT8_TYPE__
typedef __UINT8_TYPE__  uint8_t;
#endif
#ifdef __UINT16_TYPE__
typedef __UINT16_TYPE__ uint16_t;
#endif
#ifdef __UINT32_TYPE__
typedef __UINT32_TYPE__ uint32_t;
#endif
#ifdef __UINT64_TYPE__
typedef __UINT64_TYPE__ uint64_t;
#endif


// ==============================================================================
// 2. MINIMUM-WIDTH & FASTEST MINIMUM-WIDTH INTEGER TYPES
// ==============================================================================

typedef __INT_LEAST8_TYPE__   int_least8_t;
typedef __INT_LEAST16_TYPE__  int_least16_t;
typedef __INT_LEAST32_TYPE__  int_least32_t;
typedef __INT_LEAST64_TYPE__  int_least64_t;

typedef __UINT_LEAST8_TYPE__  uint_least8_t;
typedef __UINT_LEAST16_TYPE__ uint_least16_t;
typedef __UINT_LEAST32_TYPE__ uint_least32_t;
typedef __UINT_LEAST64_TYPE__ uint_least64_t;

typedef __INT_FAST8_TYPE__    int_fast8_t;
typedef __INT_FAST16_TYPE__   int_fast16_t;
typedef __INT_FAST32_TYPE__   int_fast32_t;
typedef __INT_FAST64_TYPE__   int_fast64_t;

typedef __UINT_FAST8_TYPE__   uint_fast8_t;
typedef __UINT_FAST16_TYPE__  uint_fast16_t;
typedef __UINT_FAST32_TYPE__  uint_fast32_t;
typedef __UINT_FAST64_TYPE__  uint_fast64_t;


// ==============================================================================
// 3. POINTER-SIZED & GREATEST-WIDTH INTEGER TYPES
// ==============================================================================

typedef __INTPTR_TYPE__  intptr_t;
typedef __UINTPTR_TYPE__ uintptr_t;

typedef __INTMAX_TYPE__  intmax_t;
typedef __UINTMAX_TYPE__ uintmax_t;


// ==============================================================================
// 4. EXACT-WIDTH INTEGER LIMITS
// ==============================================================================

#ifdef __INT8_MAX__
#define INT8_MAX   __INT8_MAX__
#define INT8_MIN   (-INT8_MAX - 1)
#endif
#ifdef __INT16_MAX__
#define INT16_MAX  __INT16_MAX__
#define INT16_MIN  (-INT16_MAX - 1)
#endif
#ifdef __INT32_MAX__
#define INT32_MAX  __INT32_MAX__
#define INT32_MIN  (-INT32_MAX - 1)
#endif
#ifdef __INT64_MAX__
#define INT64_MAX  __INT64_MAX__
#define INT64_MIN  (-INT64_MAX - 1)
#endif

#ifdef __UINT8_MAX__
#define UINT8_MAX  __UINT8_MAX__
#endif
#ifdef __UINT16_MAX__
#define UINT16_MAX __UINT16_MAX__
#endif
#ifdef __UINT32_MAX__
#define UINT32_MAX __UINT32_MAX__
#endif
#ifdef __UINT64_MAX__
#define UINT64_MAX __UINT64_MAX__
#endif


// ==============================================================================
// 5. MINIMUM-WIDTH & FASTEST MINIMUM-WIDTH LIMITS
// ==============================================================================

#define INT_LEAST8_MAX   __INT_LEAST8_MAX__
#define INT_LEAST8_MIN   (-INT_LEAST8_MAX - 1)
#define INT_LEAST16_MAX  __INT_LEAST16_MAX__
#define INT_LEAST16_MIN  (-INT_LEAST16_MAX - 1)
#define INT_LEAST32_MAX  __INT_LEAST32_MAX__
#define INT_LEAST32_MIN  (-INT_LEAST32_MAX - 1)
#define INT_LEAST64_MAX  __INT_LEAST64_MAX__
#define INT_LEAST64_MIN  (-INT_LEAST64_MAX - 1)

#define UINT_LEAST8_MAX  __UINT_LEAST8_MAX__
#define UINT_LEAST16_MAX __UINT_LEAST16_MAX__
#define UINT_LEAST32_MAX __UINT_LEAST32_MAX__
#define UINT_LEAST64_MAX __UINT_LEAST64_MAX__

#define INT_FAST8_MAX    __INT_FAST8_MAX__
#define INT_FAST8_MIN    (-INT_FAST8_MAX - 1)
#define INT_FAST16_MAX   __INT_FAST16_MAX__
#define INT_FAST16_MIN   (-INT_FAST16_MAX - 1)
#define INT_FAST32_MAX   __INT_FAST32_MAX__
#define INT_FAST32_MIN   (-INT_FAST32_MAX - 1)
#define INT_FAST64_MAX   __INT_FAST64_MAX__
#define INT_FAST64_MIN   (-INT_FAST64_MAX - 1)

#define UINT_FAST8_MAX   __UINT_FAST8_MAX__
#define UINT_FAST16_MAX  __UINT_FAST16_MAX__
#define UINT_FAST32_MAX  __UINT_FAST32_MAX__
#define UINT_FAST64_MAX  __UINT_FAST64_MAX__


// ==============================================================================
// 6. POINTER-SIZED, GREATEST-WIDTH & OTHER STANDARD LIMITS
// ==============================================================================

#define INTPTR_MAX   __INTPTR_MAX__
#define INTPTR_MIN   (-INTPTR_MAX - 1)
#define UINTPTR_MAX  __UINTPTR_MAX__

#define INTMAX_MAX   __INTMAX_MAX__
#define INTMAX_MIN   (-INTMAX_MAX - 1)
#define UINTMAX_MAX  __UINTMAX_MAX__

#define PTRDIFF_MAX  __PTRDIFF_MAX__
#define PTRDIFF_MIN  (-PTRDIFF_MAX - 1)

#define SIZE_MAX     __SIZE_MAX__

#ifdef __SIG_ATOMIC_MAX__
    #define SIG_ATOMIC_MAX __SIG_ATOMIC_MAX__
    #if defined(__SIG_ATOMIC_MIN__)
        #define SIG_ATOMIC_MIN __SIG_ATOMIC_MIN__
    #elif defined(__SIG_ATOMIC_UNSIGNED__)
        #define SIG_ATOMIC_MIN 0
    #else
        #define SIG_ATOMIC_MIN (-SIG_ATOMIC_MAX - 1)
    #endif
#else
    #define SIG_ATOMIC_MAX __INT_MAX__
    #define SIG_ATOMIC_MIN (-__INT_MAX__ - 1)
#endif

#ifdef __WCHAR_MAX__
    #define WCHAR_MAX __WCHAR_MAX__
    #if defined(__WCHAR_MIN__)
        #define WCHAR_MIN __WCHAR_MIN__
    #elif defined(__WCHAR_UNSIGNED__)
        #define WCHAR_MIN 0U
    #else
        #define WCHAR_MIN (-WCHAR_MAX - 1)
    #endif
#endif

#ifdef __WINT_MAX__
    #define WINT_MAX __WINT_MAX__
    #if defined(__WINT_MIN__)
        #define WINT_MIN __WINT_MIN__
    #elif defined(__WINT_UNSIGNED__)
        #define WINT_MIN 0U
    #else
        #define WINT_MIN (-WINT_MAX - 1)
    #endif
#endif


// ==============================================================================
// 7. INTEGER CONSTANT MACROS
// ==============================================================================

#define INT8_C(v)   (v)
#define INT16_C(v)  (v)
#define UINT8_C(v)  (v)
#define UINT16_C(v) (v)

#if defined(__INT32_C)
    #define INT32_C(v) __INT32_C(v)
#elif defined(__INT32_C_SUFFIX__)
    #define INT32_C(v) _JLIBC_STDINT_GLUE(v, __INT32_C_SUFFIX__)
#else
    #define INT32_C(v) (v)
#endif

#if defined(__UINT32_C)
    #define UINT32_C(v) __UINT32_C(v)
#elif defined(__UINT32_C_SUFFIX__)
    #define UINT32_C(v) _JLIBC_STDINT_GLUE(v, __UINT32_C_SUFFIX__)
#else
    #define UINT32_C(v) _JLIBC_STDINT_GLUE(v, U)
#endif

#if defined(__INT64_C)
    #define INT64_C(v) __INT64_C(v)
#elif defined(__INT64_C_SUFFIX__)
    #define INT64_C(v) _JLIBC_STDINT_GLUE(v, __INT64_C_SUFFIX__)
#elif __SIZEOF_LONG__ == 8
    #define INT64_C(v) _JLIBC_STDINT_GLUE(v, L)
#else
    #define INT64_C(v) _JLIBC_STDINT_GLUE(v, LL)
#endif

#if defined(__UINT64_C)
    #define UINT64_C(v) __UINT64_C(v)
#elif defined(__UINT64_C_SUFFIX__)
    #define UINT64_C(v) _JLIBC_STDINT_GLUE(v, __UINT64_C_SUFFIX__)
#elif __SIZEOF_LONG__ == 8
    #define UINT64_C(v) _JLIBC_STDINT_GLUE(v, UL)
#else
    #define UINT64_C(v) _JLIBC_STDINT_GLUE(v, ULL)
#endif

#if defined(__INTMAX_C)
    #define INTMAX_C(v) __INTMAX_C(v)
#elif defined(__INTMAX_C_SUFFIX__)
    #define INTMAX_C(v) _JLIBC_STDINT_GLUE(v, __INTMAX_C_SUFFIX__)
#elif __SIZEOF_LONG__ == 8
    #define INTMAX_C(v) _JLIBC_STDINT_GLUE(v, L)
#else
    #define INTMAX_C(v) _JLIBC_STDINT_GLUE(v, LL)
#endif

#if defined(__UINTMAX_C)
    #define UINTMAX_C(v) __UINTMAX_C(v)
#elif defined(__UINTMAX_C_SUFFIX__)
    #define UINTMAX_C(v) _JLIBC_STDINT_GLUE(v, __UINTMAX_C_SUFFIX__)
#elif __SIZEOF_LONG__ == 8
    #define UINTMAX_C(v) _JLIBC_STDINT_GLUE(v, UL)
#else
    #define UINTMAX_C(v) _JLIBC_STDINT_GLUE(v, ULL)
#endif

#endif