// File: ./jLibC/src/string/mem.c
// ==============================================================================
// jLibC Raw Memory Operations Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Byte-oriented implementations of raw buffer copy, overlap-safe
//              move, fill, comparison, and scanning. Compile with -fno-builtin
//              so the optimizer cannot fold loops back into recursive calls.
// ==============================================================================

#include <string.h>
#include <stdint.h>

// ==============================================================================
// 0. BUFFER COPY, FILL & COMPARISON
// ==============================================================================

void* memcpy(void* restrict dst, const void* restrict src, size_t n) {
    unsigned char* restrict       out = (unsigned char* restrict)dst;
    const unsigned char* restrict in  = (const unsigned char* restrict)src;

    for (size_t i = 0U; i < n; i++) {
        out[i] = in[i];
    }
    return dst;
}

void* memmove(void* dst, const void* src, size_t n) {
    uintptr_t dst_addr = (uintptr_t)dst;
    uintptr_t src_addr = (uintptr_t)src;

    if (n == 0U || dst_addr == src_addr) {
        return dst;
    }

    unsigned char*       out = (unsigned char*)dst;
    const unsigned char* in  = (const unsigned char*)src;

    // Integer comparison avoids relational UB on unrelated object pointers.
    if (dst_addr < src_addr) {
        for (size_t i = 0U; i < n; i++) {
            out[i] = in[i];
        }
    } else {
        size_t i = n;
        while (i > 0U) {
            i--;
            out[i] = in[i];
        }
    }
    return dst;
}

void* memset(void* dst, int c, size_t n) {
    unsigned char* out  = (unsigned char*)dst;
    unsigned char  byte = (unsigned char)c;

    for (size_t i = 0U; i < n; i++) {
        out[i] = byte;
    }
    return dst;
}

int memcmp(const void* s1, const void* s2, size_t n) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;

    for (size_t i = 0U; i < n; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}

void* memchr(const void* s, int c, size_t n) {
    const unsigned char* ptr    = (const unsigned char*)s;
    unsigned char        target = (unsigned char)c;

    for (size_t i = 0U; i < n; i++) {
        if (ptr[i] == target) {
            return (void*)(uintptr_t)(ptr + i);
        }
    }
    return NULL;
}