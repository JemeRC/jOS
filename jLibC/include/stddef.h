// File: ./jLibC/include/stddef.h
// ==============================================================================
// jLibC Common Definitions Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines ISO C11/C17 fundamental types (size_t, ptrdiff_t,
//              wchar_t, max_align_t), NULL, and offsetof() derived from GCC
//              and Clang built-in macros.
// ==============================================================================

#ifndef JOS_JLIBC_STDDEF_H
#define JOS_JLIBC_STDDEF_H

// ==============================================================================
// 0. FUNDAMENTAL TYPES
// ==============================================================================

// Signed integer type resulting from subtracting two pointers.
typedef __PTRDIFF_TYPE__ ptrdiff_t;

// Unsigned integer type returned by sizeof and alignof.
typedef __SIZE_TYPE__    size_t;

// Wide character type (built-in keyword in C++).
#ifndef __cplusplus
typedef __WCHAR_TYPE__   wchar_t;
#endif

// Type with the strictest fundamental alignment supported by the target ABI.
#if (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L) || \
    (defined(__cplusplus) && __cplusplus >= 201103L)
typedef struct {
#if defined(__cplusplus)
    alignas(long long)   long long   __jlibc_ll;
    alignas(long double) long double __jlibc_ld;
#else
    _Alignas(long long)   long long   __jlibc_ll;
    _Alignas(long double) long double __jlibc_ld;
#endif
} max_align_t;
#endif

// C23 null pointer type.
#if !defined(__cplusplus) && defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
typedef typeof(nullptr) nullptr_t;
#endif


// ==============================================================================
// 1. NULL POINTER & MEMBER OFFSET MACROS
// ==============================================================================

#ifndef NULL
#ifdef __cplusplus
    #if __cplusplus >= 201103L
        #define NULL nullptr
    #else
        #define NULL 0L
    #endif
#else
    #define NULL ((void*)0)
#endif
#endif

#ifndef offsetof
#if defined(__GNUC__) || defined(__clang__)
    #define offsetof(type, member) __builtin_offsetof(type, member)
#else
    #define offsetof(type, member) ((size_t)&(((type*)0)->member))
#endif
#endif

#endif