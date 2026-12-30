// File: ./jLibC/include/fnmatch.h
// ==============================================================================
// jLibC Filename Pattern Matching Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares fnmatch() and POSIX/common FNM_* flags and return codes.
// ==============================================================================

#ifndef JOS_JLIBC_FNMATCH_H
#define JOS_JLIBC_FNMATCH_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. MATCH FLAGS
// ==============================================================================

// Treat backslash as an ordinary character instead of an escape prefix.
#define FNM_NOESCAPE    0x01

// Slash in string must be matched explicitly by slash in pattern.
#define FNM_PATHNAME    0x02

// Leading period in string (or after '/' with FNM_PATHNAME) must be matched
// explicitly by a period in pattern.
#define FNM_PERIOD      0x04

// Perform ASCII case-insensitive matching (extension).
#define FNM_CASEFOLD    0x08

// Match if pattern matches a leading directory prefix followed by '/' (ext.).
#define FNM_LEADING_DIR 0x10


// ==============================================================================
// 1. RETURN CODES
// ==============================================================================

#define FNM_NOMATCH     1
#define FNM_NOSYS       (-1)


// ==============================================================================
// 2. ENTRY POINT
// ==============================================================================

// Returns 0 if string matches pattern according to flags, FNM_NOMATCH otherwise.
int fnmatch(const char* pattern, const char* string, int flags);

#ifdef __cplusplus
}
#endif

#endif