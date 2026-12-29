// File: ./src/kernel/lib/panic.h
// ==============================================================================
// jOS Kernel Panic Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the fatal error reporting routines used when the kernel
//              encounters an unrecoverable invariant failure or CPU exception.
//              Provides both a split begin/end API (for dumping CPU registers
//              in exception handlers) and a one-shot PANIC() macro.
// ==============================================================================

#ifndef PANIC_H
#define PANIC_H

#include <stdarg.h>


// ==============================================================================
// 0. SPLIT PANIC API (FOR EXCEPTION HANDLERS)
// ==============================================================================
// Architecture fault handlers call panic_begin(), print architecture-specific
// register dumps via kprintf(), and then finish by calling panic_end().

// Disables interrupts, guards against recursive panics, and prints a red banner.
// Returns 1 on the first panic entry (halting immediately on re-entry).
int panic_begin(const char* title);

// Prints the closing divider and halts the CPU permanently. The noreturn
// attribute tells the compiler execution never continues past this call.
__attribute__((noreturn))
void panic_end(void);


// ==============================================================================
// 1. ONE-SHOT PANIC HELPERS
// ==============================================================================

// Prints a formatted fatal error message inside a panic banner and halts.
// Format checking validates specifier/argument types just like kprintf().
__attribute__((noreturn, format(printf, 1, 2)))
void kpanic(const char* fmt, ...);

// Convenience macro that automatically prepends the exact source file path and
// line number where the failure occurred. '##__VA_ARGS__' removes the trailing
// comma when no extra format arguments are supplied.
#define PANIC(fmt, ...) kpanic("%s:%d: " fmt, __FILE__, __LINE__, ##__VA_ARGS__)

#endif