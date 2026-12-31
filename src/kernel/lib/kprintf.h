// File: ./src/kernel/lib/kprintf.h
// ==============================================================================
// jOS Kernel Formatted Output Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the freestanding printf-like formatting functions used
//              for kernel boot logs, diagnostics, and panic messages without
//              depending on a hosted C standard library.
// ==============================================================================

#ifndef KPRINTF_H
#define KPRINTF_H

// Compiler-provided header for variadic arguments (va_list, va_start, va_arg).
// Unlike libc headers, <stdarg.h> is always available under -ffreestanding.
#include <stdarg.h>
#include <stddef.h>

// Return the number of bytes stored, excluding the terminating NUL.
size_t kvformat(char* buf, size_t capacity, const char* fmt, va_list ap);
__attribute__((format(printf, 3, 4)))
size_t kformat(char* buf, size_t capacity, const char* fmt, ...);


// ==============================================================================
// 0. FORMATTING INTERFACE
// ==============================================================================

// Formats and prints text using an already-initialized va_list. Useful for
// wrapper functions such as kpanic() that forward their own variadic arguments.
void kvprintf(const char* fmt, va_list ap);

// Prints formatted output to the active console. The format attribute lets
// Clang/GCC check format specifiers against argument types at compile time
// (argument 1 is the format string, argument 2 is the first variadic argument).
__attribute__((format(printf, 1, 2)))
void kprintf(const char* fmt, ...);

// Keep format checking for optional initialization diagnostics.
#if JOS_DEBUG
#define boot_trace(...) kprintf(__VA_ARGS__)
#else
#define boot_trace(...) do { if (0) kprintf(__VA_ARGS__); } while (0)
#endif

#endif
