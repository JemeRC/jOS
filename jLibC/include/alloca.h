// File: ./jLibC/include/alloca.h
// ==============================================================================
// jLibC Stack Allocation Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares the non-standard alloca() stack-frame allocator mapped
//              directly to the compiler built-in.
// ==============================================================================

#ifndef JOS_JLIBC_ALLOCA_H
#define JOS_JLIBC_ALLOCA_H

#include <stddef.h>

// ==============================================================================
// 0. AUTOMATIC STACK ALLOCATION
// ==============================================================================

#undef alloca

#if defined(__GNUC__) || defined(__clang__)
    // Allocates size bytes on the caller's stack frame; freed automatically
    // when the calling function returns. Does not perform bounds checks.
    #define alloca(size) __builtin_alloca(size)
#else
    #error "<alloca.h> requires compiler built-in support"
#endif

#endif