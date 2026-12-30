// File: ./jLibC/include/stdckdint.h
// ==============================================================================
// jLibC Checked Integer Arithmetic Header (ISO C23)
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines type-generic overflow-checked integer arithmetic macros
//              (ckd_add, ckd_sub, ckd_mul) backed by GCC/Clang built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_STDCKDINT_H
#define JOS_JLIBC_STDCKDINT_H

#include <stdbool.h>

// ==============================================================================
// 0. VERSION & CHECKED ARITHMETIC MACROS
// ==============================================================================

#define __STDC_VERSION_STDCKDINT_H__ 202311L

#if defined(__GNUC__) || defined(__clang__)
    // Stores the wrapped arithmetic result into *result and returns true if
    // signed/unsigned overflow occurred relative to the type of *result.
    #define ckd_add(result, a, b) __builtin_add_overflow((a), (b), (result))
    #define ckd_sub(result, a, b) __builtin_sub_overflow((a), (b), (result))
    #define ckd_mul(result, a, b) __builtin_mul_overflow((a), (b), (result))
#else
    #error "<stdckdint.h> requires GCC/Clang overflow built-ins"
#endif

#endif