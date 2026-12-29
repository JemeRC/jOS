// File: ./jLibC/src/string/str_scan.c
// ==============================================================================
// jLibC String Search, Span and Tokenization Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements character/substring searches, 256-bit stack-bitmap
//              span checks (zero heap usage), and reentrant/static tokenizers.
// ==============================================================================

#include <string.h>
#include <stdint.h>

// ==============================================================================
// 0. STACK BITMAP HELPERS
// ==============================================================================

// Encodes all non-NUL bytes from set into a 32-byte membership mask.
static void build_byte_mask(unsigned char mask[32], const char* set) {
    for (size_t i = 0U; i < 32U; i++) {
        mask[i] = 0U;
    }
    for (size_t i = 0U; set[i] != '\0'; i++) {
        unsigned char b = (unsigned char)set[i];
        mask[b >> 3] |= (unsigned char)(1U << (b & 7U));
    }
}

static int mask_contains(const unsigned char mask[32], unsigned char b) {
    return (mask[b >> 3] & (unsigned char)(1U << (b & 7U))) != 0U;
}


// ==============================================================================
// 1. SEARCH & SPAN FUNCTIONS
// ==============================================================================

char* strchr(const char* s, int c) {
    unsigned char target = (unsigned char)c;

    // The terminating '\0' participates in the search.
    for (;;) {
        if ((unsigned char)*s == target) {
            return (char*)(uintptr_t)s;
        }
        if (*s == '\0') {
            return NULL;
        }
        s++;
    }
}

char* strrchr(const char* s, int c) {
    unsigned char target = (unsigned char)c;
    const char*   found  = NULL;

    for (;;) {
        if ((unsigned char)*s == target) {
            found = s;
        }
        if (*s == '\0') {
            return (char*)(uintptr_t)found;
        }
        s++;
    }
}

size_t strspn(const char* s, const char* accept) {
    unsigned char mask[32];
    build_byte_mask(mask, accept);

    size_t len = 0U;
    while (s[len] != '\0' && mask_contains(mask, (unsigned char)s[len])) {
        len++;
    }
    return len;
}

size_t strcspn(const char* s, const char* reject) {
    unsigned char mask[32];
    build_byte_mask(mask, reject);

    size_t len = 0U;
    while (s[len] != '\0' && !mask_contains(mask, (unsigned char)s[len])) {
        len++;
    }
    return len;
}

char* strpbrk(const char* s, const char* accept) {
    size_t off = strcspn(s, accept);
    return (s[off] != '\0') ? (char*)(uintptr_t)(s + off) : NULL;
}

char* strstr(const char* haystack, const char* needle) {
    if (*needle == '\0') {
        return (char*)(uintptr_t)haystack;
    }

    unsigned char lead = (unsigned char)*needle;
    for (const char* h = haystack; *h != '\0'; h++) {
        if ((unsigned char)*h != lead) {
            continue;
        }
        size_t i = 1U;
        while (needle[i] != '\0' && h[i] == needle[i]) {
            i++;
        }
        if (needle[i] == '\0') {
            return (char*)(uintptr_t)h;
        }
    }
    return NULL;
}


// ==============================================================================
// 2. TOKENIZATION
// ==============================================================================

char* strtok_r(char* restrict str, const char* restrict delim,
               char** restrict saveptr) {
    char* cur = (str != NULL) ? str : *saveptr;
    if (cur == NULL) {
        return NULL;
    }

    cur += strspn(cur, delim);
    if (*cur == '\0') {
        *saveptr = NULL;
        return NULL;
    }

    char* tok = cur;
    cur += strcspn(cur, delim);

    if (*cur != '\0') {
        *cur     = '\0';
        *saveptr = cur + 1;
    } else {
        *saveptr = NULL;
    }
    return tok;
}

char* strtok(char* restrict str, const char* restrict delim) {
    static char* g_strtok_cursor = NULL;
    return strtok_r(str, delim, &g_strtok_cursor);
}