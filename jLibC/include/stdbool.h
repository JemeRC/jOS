// File: ./jLibC/include/stdbool.h
// ==============================================================================
// jLibC Boolean Type and Values Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines the ISO C99/C11/C17 boolean macros (bool, true, false)
//              and __bool_true_false_are_defined while staying compatible with
//              C23 and C++, where bool/true/false are built-in keywords.
// ==============================================================================

#ifndef JOS_JLIBC_STDBOOL_H
#define JOS_JLIBC_STDBOOL_H

// ==============================================================================
// 0. BOOLEAN TYPE & LITERAL MACROS
// ==============================================================================

// In C++ and C23+, bool/true/false are language keywords and must not be
// redefined as macros. In earlier C standards (C99/C11/C17), true and false
// expand to plain integer constants so they remain usable in #if directives.
#if !defined(__cplusplus) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#define bool  _Bool
#define true  1
#define false 0
#endif


// ==============================================================================
// 1. FEATURE INDICATOR MACRO
// ==============================================================================

// Signals that bool, true, and false are available (required by ISO C 7.18;
// kept for backwards compatibility in C23 and C++).
#define __bool_true_false_are_defined 1

#endif