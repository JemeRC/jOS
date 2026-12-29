// File: ./jLibC/src/string/str_dup.c
// ==============================================================================
// jLibC Heap String Duplication Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Isolated from str_ext.c so callers using only strerror() or
//              perror() do not pull malloc() and the 64 KiB .bss heap arena
//              into small user binaries.
// ==============================================================================

#include <string.h>

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

// ==============================================================================
// 0. HEAP DUPLICATION
// ==============================================================================

char* strdup(const char* s) {
    if (s == NULL) {
        errno = EINVAL;
        return NULL;
    }

    size_t len = strlen(s);
    if (len == SIZE_MAX) {
        errno = ENOMEM;
        return NULL;
    }

    char* copy = (char*)malloc(len + 1U);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, len + 1U);
    return copy;
}

char* strndup(const char* s, size_t n) {
    if (s == NULL) {
        errno = EINVAL;
        return NULL;
    }

    size_t len = strnlen(s, n);
    if (len == SIZE_MAX) {
        errno = ENOMEM;
        return NULL;
    }

    char* copy = (char*)malloc(len + 1U);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0U) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}