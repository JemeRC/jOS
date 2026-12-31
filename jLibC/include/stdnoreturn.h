// File: ./jLibC/include/stdnoreturn.h
// ==============================================================================
// jLibC Non-Returning Function Specifier Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines the ISO C11/C17 noreturn convenience macro mapped to
//              _Noreturn. Left empty under C23 and C++ for compatibility.
// ==============================================================================

#ifndef JOS_JLIBC_STDNORETURN_H
#define JOS_JLIBC_STDNORETURN_H

// ==============================================================================
// 0. NORETURN SPECIFIER MACRO
// ==============================================================================

#if !defined(__cplusplus) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#define noreturn _Noreturn
#endif

#endif