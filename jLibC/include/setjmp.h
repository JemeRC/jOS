// File: ./jLibC/include/setjmp.h
// ==============================================================================
// jLibC Non-Local Jump Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares jmp_buf, setjmp(), and longjmp() per ISO C11/C17.
//              Buffer sizes match the callee-saved registers of each LP64 ABI.
// ==============================================================================

#ifndef JOS_JLIBC_SETJMP_H
#define JOS_JLIBC_SETJMP_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. ARCHITECTURE-SPECIFIC JUMP BUFFER
// ==============================================================================

#if defined(__x86_64__)
    // rbx, rbp, r12-r15, rsp, rip (8 * 8 = 64 bytes).
    #define _JLIBC_JMP_BUF_LEN 8
#elif defined(__aarch64__)
    // x19-x28, x29 (fp), x30 (lr), sp, pad, d8-d15 (22 * 8 = 176 bytes).
    #define _JLIBC_JMP_BUF_LEN 22
#elif defined(__riscv) && (__riscv_xlen == 64)
    // s0-s11, ra, sp, fs0-fs11 (26 * 8 = 208 bytes).
    #define _JLIBC_JMP_BUF_LEN 26
#else
    #error "jLibC <setjmp.h>: unsupported target architecture"
#endif

// Saved calling-environment state populated by setjmp() and consumed by longjmp().
typedef unsigned long jmp_buf[_JLIBC_JMP_BUF_LEN];


// ==============================================================================
// 1. COMPILER ATTRIBUTES & ENTRY POINTS
// ==============================================================================

#if defined(__GNUC__) || defined(__clang__)
    #define _JLIBC_RETURNS_TWICE __attribute__((__returns_twice__))
#else
    #define _JLIBC_RETURNS_TWICE
#endif

#if defined(__cplusplus) && __cplusplus >= 201103L
    #define _JLIBC_SJ_NORETURN [[noreturn]]
#elif defined(__GNUC__) || defined(__clang__)
    #define _JLIBC_SJ_NORETURN __attribute__((__noreturn__))
#else
    #define _JLIBC_SJ_NORETURN _Noreturn
#endif

// Saves the current execution context into env. Returns 0 on direct return,
// or the non-zero value passed to longjmp() (1 if val was 0).
int setjmp(jmp_buf env) _JLIBC_RETURNS_TWICE;

// Restores the context saved in env and transfers control back to setjmp().
_JLIBC_SJ_NORETURN void longjmp(jmp_buf env, int val);

// ISO C requires setjmp to be visible as a macro; guard prevents redefinition
// warnings when host_prefix.h aliases setjmp -> j_setjmp.
#ifndef setjmp
    #define setjmp(env) setjmp(env)
#endif

#ifdef __cplusplus
}
#endif

#endif