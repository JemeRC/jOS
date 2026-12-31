// File: ./jLibC/include/sys/cdefs.h
// ==============================================================================
// jLibC BSD/Unix Compiler Definitions Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Provides classic BSD/glibc declaration, token, attribute, and
//              branch-prediction compatibility macros for ported Unix code.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_CDEFS_H
#define JOS_JLIBC_SYS_CDEFS_H

// ==============================================================================
// 0. C/C++ LINKAGE & PREPROCESSOR HELPERS
// ==============================================================================

#ifdef __cplusplus
    #define __BEGIN_DECLS extern "C" {
    #define __END_DECLS   }
    #define __THROW       throw()
    #define __THROWNL     throw()
    #define __NTH(fct)    fct throw()
#else
    #define __BEGIN_DECLS
    #define __END_DECLS
    #define __THROW
    #define __THROWNL
    #define __NTH(fct)    fct
#endif

#ifndef __P
#define __P(protos)     protos
#endif

#ifndef __CONCAT
#define __CONCAT1(x, y) x##y
#define __CONCAT(x, y)  __CONCAT1(x, y)
#endif

#ifndef __STRING
#define __STRING(x)     #x
#endif

#ifndef __arraycount
#define __arraycount(a) (sizeof(a) / sizeof((a)[0]))
#endif


// ==============================================================================
// 1. QUALIFIER & EXTENSION COMPATIBILITY
// ==============================================================================

#ifndef __const
#define __const    const
#endif
#ifndef __signed
#define __signed   signed
#endif
#ifndef __volatile
#define __volatile volatile
#endif
#ifndef __inline
#define __inline   inline
#endif
#ifndef __restrict
#if defined(__cplusplus)
    #if defined(__GNUC__) || defined(__clang__)
        #define __restrict __restrict__
    #else
        #define __restrict
    #endif
#else
    #define __restrict restrict
#endif
#endif

#if !defined(__GNUC__) && !defined(__clang__)
    #ifndef __attribute__
    #define __attribute__(x)
    #endif
    #ifndef __extension__
    #define __extension__
    #endif
#endif


// ==============================================================================
// 2. FUNCTION, TYPE & VARIABLE ATTRIBUTES
// ==============================================================================

#if defined(__GNUC__) || defined(__clang__)
    #define __dead2              __attribute__((__noreturn__))
    #define __noreturn           __attribute__((__noreturn__))
    #define __pure2              __attribute__((__const__))
    #define __unused             __attribute__((__unused__))
    #define __used               __attribute__((__used__))
    #define __packed             __attribute__((__packed__))
    #define __aligned(x)         __attribute__((__aligned__(x)))
    #define __section(x)         __attribute__((__section__(x)))
    #define __weak               __attribute__((__weak__))
    #define __deprecated         __attribute__((__deprecated__))
    #define __always_inline      inline __attribute__((__always_inline__))
    #define __noinline           __attribute__((__noinline__))
    #define __warn_unused_result __attribute__((__warn_unused_result__))
    #define __nonnull(args)      __attribute__((__nonnull__ args))
    #define __format_arg(x)      __attribute__((__format_arg__(x)))
    #define __printflike(f, a)   __attribute__((__format__(__printf__, f, a)))
    #define __scanflike(f, a)    __attribute__((__format__(__scanf__, f, a)))
    #define __predict_true(exp)  __builtin_expect(!!(exp), 1)
    #define __predict_false(exp) __builtin_expect(!!(exp), 0)
#else
    #define __dead2
    #define __noreturn
    #define __pure2
    #define __unused
    #define __used
    #define __packed
    #define __aligned(x)
    #define __section(x)
    #define __weak
    #define __deprecated
    #define __always_inline      inline
    #define __noinline
    #define __warn_unused_result
    #define __nonnull(args)
    #define __format_arg(x)
    #define __printflike(f, a)
    #define __scanflike(f, a)
    #define __predict_true(exp)  (exp)
    #define __predict_false(exp) (exp)
#endif

#ifndef __likely
#define __likely(x)   __predict_true(x)
#endif
#ifndef __unlikely
#define __unlikely(x) __predict_false(x)
#endif

#endif