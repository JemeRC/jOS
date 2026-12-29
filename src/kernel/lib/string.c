// File: ./src/kernel/lib/string.c
// ==============================================================================
// jOS Freestanding Memory & String Routines Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Provides simple byte-wise implementations of memcpy(), memmove(),
//              memset(), memcmp(), and basic C-string helpers. Copying one byte
//              at a time keeps every operation safe for unaligned addresses on
//              strict targets such as AArch64 and RISC-V.
// ==============================================================================

#include <lib/string.h>
#include <stdint.h>


// ==============================================================================
// 0. MEMORY COPY, FILL, AND COMPARISON
// ==============================================================================
// Pointers inside copy/fill loops are qualified 'volatile' so future higher
// optimization levels (-O2/-O3) cannot recognize the loop pattern and replace
// it with an infinitely recursive call back to memcpy() or memset().

// Copies n bytes forward from non-overlapping source src to destination dest.
void* memcpy(void* dest, const void* src, size_t n) {
    volatile unsigned char* d = (volatile unsigned char*)dest;
    const volatile unsigned char* s = (const volatile unsigned char*)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
    return dest;
}

// Overlap-safe byte copy. Converting pointers to uintptr_t avoids undefined
// behavior when comparing addresses that may not share the same C object.
void* memmove(void* dest, const void* src, size_t n) {
    volatile unsigned char* d = (volatile unsigned char*)dest;
    const volatile unsigned char* s = (const volatile unsigned char*)src;
    uintptr_t da = (uintptr_t)dest;
    uintptr_t sa = (uintptr_t)src;

    // Nothing to move if source equals destination or byte count is zero.
    if (da == sa || n == 0) {
        return dest;
    }

    if (da < sa) {
        // Destination starts before source: copy forward so unread bytes remain intact.
        for (size_t i = 0; i < n; i++) {
            d[i] = s[i];
        }
    } else {
        // Destination starts after source: copy backward from the end to prevent
        // overwriting trailing source bytes before they are read.
        for (size_t i = n; i > 0; i--) {
            d[i - 1] = s[i - 1];
        }
    }
    return dest;
}

// Fills the first n bytes at dest with (unsigned char)c.
void* memset(void* dest, int c, size_t n) {
    volatile unsigned char* d = (volatile unsigned char*)dest;
    unsigned char val = (unsigned char)c;
    for (size_t i = 0; i < n; i++) {
        d[i] = val;
    }
    return dest;
}

// Compares n bytes sequentially as unsigned values (required by the C standard
// so bytes >= 0x80 sort greater than bytes <= 0x7F regardless of char signedness).
int memcmp(const void* s1, const void* s2, size_t n) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}


// ==============================================================================
// 1. C-STRING UTILITIES
// ==============================================================================

// Counts bytes until the terminating '\0'.
size_t strlen(const char* s) {
    size_t len = 0;
    while (s[len] != '\0') {
        len++;
    }
    return len;
}

// Bounded variant of strlen() — stops once maxlen bytes have been scanned.
size_t strnlen(const char* s, size_t maxlen) {
    size_t len = 0;
    while (len < maxlen && s[len] != '\0') {
        len++;
    }
    return len;
}

// Compares two NUL-terminated strings using unsigned byte ordering.
int strcmp(const char* s1, const char* s2) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

// Compares up to n bytes of two C strings using unsigned byte ordering.
int strncmp(const char* s1, const char* s2, size_t n) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
        if (a[i] == '\0') {
            return 0;
        }
    }
    return 0;
}