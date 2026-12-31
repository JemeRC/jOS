// File: ./jLibC/include/stdarg.h
// ==============================================================================
// jLibC Variable Arguments Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines va_list and ISO C11/C17 variadic argument traversal
//              macros backed by GCC and Clang compiler built-ins.
// ==============================================================================

#ifndef JOS_JLIBC_STDARG_H
#define JOS_JLIBC_STDARG_H

// ==============================================================================
// 0. VARIADIC ARGUMENT LIST TYPE & MACROS
// ==============================================================================

// Opaque state object tracking variadic argument retrieval.
typedef __builtin_va_list va_list;

// Initializes ap to traverse arguments following param.
#define va_start(ap, param) __builtin_va_start((ap), (param))

// Retrieves the next argument interpreted as type and advances ap.
#define va_arg(ap, type)    __builtin_va_arg((ap), type)

// Ends traversal of ap and releases any target-specific state.
#define va_end(ap)          __builtin_va_end(ap)

// Initializes dest as an independent copy of src at its current position.
#define va_copy(dest, src)  __builtin_va_copy((dest), (src))

#endif