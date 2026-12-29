// File: ./src/kernel/lib/string.h
// ==============================================================================
// jOS Freestanding Memory & String Routines Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the four fundamental memory manipulation primitives
//              required by the C compiler even in -ffreestanding builds, plus
//              bounded and unbounded C-string utilities used by DTB/ACPI
//              parsers, drivers, and future kernel shell code.
// ==============================================================================

#ifndef STRING_H
#define STRING_H

// Compiler-provided freestanding header defining size_t for the target ABI.
#include <stddef.h>


// ==============================================================================
// 0. STANDARD MEMORY PRIMITIVES
// ==============================================================================

// Copies n bytes from src to dest. The two regions must NOT overlap.
// Returns the original dest pointer.
void* memcpy(void* dest, const void* src, size_t n);

// Copies n bytes from src to dest safely even when the two regions overlap.
// Returns the original dest pointer.
void* memmove(void* dest, const void* src, size_t n);

// Fills n bytes starting at dest with the low 8 bits of c.
// Returns the original dest pointer.
void* memset(void* dest, int c, size_t n);

// Compares the first n bytes of s1 and s2 as unsigned byte values.
// Returns 0 if equal, < 0 if s1 < s2, or > 0 if s1 > s2 at the first mismatch.
int   memcmp(const void* s1, const void* s2, size_t n);


// ==============================================================================
// 1. C-STRING UTILITIES
// ==============================================================================

// Returns the length of NUL-terminated string s (excluding the trailing '\0').
size_t strlen(const char* s);

// Returns the length of s, stopping after at most maxlen bytes (safe for
// untrusted or fixed-width firmware buffers such as DTB/ACPI tables).
size_t strnlen(const char* s, size_t maxlen);

// Lexicographically compares NUL-terminated strings s1 and s2 as unsigned bytes.
int    strcmp(const char* s1, const char* s2);

// Lexicographically compares at most n bytes of s1 and s2 as unsigned bytes,
// stopping early at the first mismatch or NUL terminator.
int    strncmp(const char* s1, const char* s2, size_t n);

#endif