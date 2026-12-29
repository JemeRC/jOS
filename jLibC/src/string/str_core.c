// File: ./jLibC/src/string/str_core.c
// ==============================================================================
// jLibC Core String Operations Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements string length, copy, concatenation, unsigned-byte
//              lexicographic comparison, and "C"-locale collation helpers.
// ==============================================================================

#include <string.h>

// ==============================================================================
// 0. LENGTH & COPY
// ==============================================================================

size_t strlen(const char* s) {
    size_t len = 0U;
    while (s[len] != '\0') {
        len++;
    }
    return len;
}

size_t strnlen(const char* s, size_t maxlen) {
    size_t len = 0U;
    while (len < maxlen && s[len] != '\0') {
        len++;
    }
    return len;
}

char* strcpy(char* restrict dst, const char* restrict src) {
    size_t i = 0U;
    for (;;) {
        dst[i] = src[i];
        if (src[i] == '\0') {
            break;
        }
        i++;
    }
    return dst;
}

char* strncpy(char* restrict dst, const char* restrict src, size_t n) {
    size_t i = 0U;
    while (i < n && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    // Zero-pad remaining slots; dst has no terminator if strlen(src) >= n.
    while (i < n) {
        dst[i] = '\0';
        i++;
    }
    return dst;
}


// ==============================================================================
// 1. CONCATENATION
// ==============================================================================

char* strcat(char* restrict dst, const char* restrict src) {
    strcpy(dst + strlen(dst), src);
    return dst;
}

char* strncat(char* restrict dst, const char* restrict src, size_t n) {
    if (n == 0U) {
        return dst;
    }

    char*  tail = dst + strlen(dst);
    size_t i    = 0U;
    while (i < n && src[i] != '\0') {
        tail[i] = src[i];
        i++;
    }
    tail[i] = '\0';
    return dst;
}


// ==============================================================================
// 2. COMPARISON & "C"-LOCALE COLLATION
// ==============================================================================

int strcmp(const char* s1, const char* s2) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;

    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)*a - (int)*b;
}

int strncmp(const char* s1, const char* s2, size_t n) {
    const unsigned char* a = (const unsigned char*)s1;
    const unsigned char* b = (const unsigned char*)s2;

    for (size_t i = 0U; i < n; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
        if (a[i] == '\0') {
            return 0;
        }
    }
    return 0;
}

int strcoll(const char* s1, const char* s2) {
    return strcmp(s1, s2);
}

size_t strxfrm(char* restrict dst, const char* restrict src, size_t n) {
    size_t len = strlen(src);

    // Per ISO C, dst may be NULL when n is 0 to query required buffer length.
    if (n > 0U && dst != NULL) {
        size_t copy_len = (len < n) ? len : (n - 1U);
        if (copy_len > 0U) {
            memcpy(dst, src, copy_len);
        }
        dst[copy_len] = '\0';
    }
    return len;
}