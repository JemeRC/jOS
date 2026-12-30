// File: ./jLibC/include/strings.h
// ==============================================================================
// jLibC Legacy & Case-Insensitive String Operations
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares POSIX case-insensitive comparison and first-set-bit
//              helpers built strictly on user-space logic.
// ==============================================================================

#ifndef JOS_JLIBC_STRINGS_H
#define JOS_JLIBC_STRINGS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Case-insensitive comparison under the single-byte C locale.
int strcasecmp(const char* a, const char* b);

// Bounded case-insensitive comparison up to limit bytes.
int strncasecmp(const char* a, const char* b, size_t limit);

// Returns 1-based index of the least significant set bit, or 0 when value is 0.
int ffs(int value);
int ffsl(long value);
int ffsll(long long value);

#ifdef __cplusplus
}
#endif

#endif