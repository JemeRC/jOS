// File: ./jLibC/include/stdalign.h
// ==============================================================================
// jLibC Alignment Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines ISO C11/C17 alignment macros (alignas, alignof) and
//              availability indicators while remaining compatible with C23 and
//              C++, where alignas and alignof are built-in keywords.
// ==============================================================================

#ifndef JOS_JLIBC_STDALIGN_H
#define JOS_JLIBC_STDALIGN_H

// ==============================================================================
// 0. ALIGNMENT KEYWORD MACROS
// ==============================================================================

#if !defined(__cplusplus) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#define alignas _Alignas
#define alignof _Alignof
#endif


// ==============================================================================
// 1. FEATURE INDICATOR MACROS
// ==============================================================================

#define __alignas_is_defined 1
#define __alignof_is_defined 1

#endif