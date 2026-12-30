// File: ./jLibC/src/libgen/libgen.c
// ==============================================================================
// jLibC Pathname Parsing Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements POSIX basename() and dirname() with full handling of
//              NULL, empty paths, trailing slashes, and root-only paths.
// ==============================================================================

#include <libgen.h>
#include <stddef.h>
#include <string.h>

// ==============================================================================
// 0. INTERNAL STATIC FALLBACK STRINGS
// ==============================================================================

static char g_dot[]   = ".";
static char g_slash[] = "/";


// ==============================================================================
// 1. PATHNAME DECOMPOSITION
// ==============================================================================

char* basename(char* path) {
    if (!path || path[0] == '\0') {
        return g_dot;
    }

    size_t len = strlen(path);

    // Strip trailing '/' while preserving at least one character.
    while (len > 1U && path[len - 1U] == '/') {
        path[--len] = '\0';
    }

    // Path consisted solely of '/'.
    if (len == 1U && path[0] == '/') {
        return g_slash;
    }

    // Scan backward to the slash immediately before the final component.
    size_t i = len;
    while (i > 0U && path[i - 1U] != '/') {
        i--;
    }

    return path + i;
}

char* dirname(char* path) {
    if (!path || path[0] == '\0') {
        return g_dot;
    }

    size_t len = strlen(path);

    // Strip trailing '/'.
    while (len > 1U && path[len - 1U] == '/') {
        len--;
    }

    // Path consisted solely of '/'.
    if (len == 1U && path[0] == '/') {
        return g_slash;
    }

    // Strip the final component.
    while (len > 0U && path[len - 1U] != '/') {
        len--;
    }

    // No slash remained: parent directory is current directory.
    if (len == 0U) {
        return g_dot;
    }

    // Strip redundant slashes separating parent from removed component.
    while (len > 1U && path[len - 1U] == '/') {
        len--;
    }

    path[len] = '\0';
    return path;
}