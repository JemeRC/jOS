// File: ./jLibC/include/assert.h
// ==============================================================================
// jLibC Diagnostic Assertions Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares assert() with ISO C11/C17 re-inclusion semantics
//              controlled by NDEBUG, the runtime failure hook, and the C11
//              static_assert alias.
// ==============================================================================

#ifndef JOS_JLIBC_ASSERT_H
#define JOS_JLIBC_ASSERT_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. INTERNAL ATTRIBUTES & FAILURE HOOK
// ==============================================================================

#ifndef JOS_JLIBC_NORETURN
#if defined(__cplusplus) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L)
    #define JOS_JLIBC_NORETURN [[noreturn]]
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
    #define JOS_JLIBC_NORETURN _Noreturn
#elif defined(__GNUC__) || defined(__clang__)
    #define JOS_JLIBC_NORETURN __attribute__((noreturn))
#else
    #define JOS_JLIBC_NORETURN
#endif
#endif

// Reports a failed runtime assertion to stderr and terminates via abort().
JOS_JLIBC_NORETURN void __jlibc_assert_fail(const char* expr,
                                            const char* file,
                                            int line,
                                            const char* func);

#ifdef __cplusplus
}
#endif

#endif // JOS_JLIBC_ASSERT_H


// ==============================================================================
// 1. STATIC & RUNTIME ASSERTION MACROS
// ==============================================================================
// Intentionally outside the header guard so redefining or undefining NDEBUG
// followed by re-including <assert.h> updates assert() per ISO C 7.2.

#if !defined(__cplusplus) && !defined(static_assert)
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L && __STDC_VERSION__ < 202311L
#define static_assert _Static_assert
#endif
#endif

#undef assert

#ifdef NDEBUG
#define assert(expr) ((void)0)
#else
#define assert(expr) \
    ((expr) ? (void)0 : __jlibc_assert_fail(#expr, __FILE__, __LINE__, __func__))
#endif