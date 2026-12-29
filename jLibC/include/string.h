// File: ./jLibC/include/string.h
// ==============================================================================
// jLibC Memory and String Manipulation Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C11/C17 raw memory and NUL-terminated string routines
//              plus common POSIX extensions (strnlen, strtok_r, strdup, strndup,
//              strerror_r). Comparisons operate on unsigned char values.
// ==============================================================================

#ifndef JOS_JLIBC_STRING_H
#define JOS_JLIBC_STRING_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. RAW MEMORY OPERATIONS
// ==============================================================================

// Copies n bytes from src to non-overlapping dst. Returns dst.
void* memcpy(void* restrict dst, const void* restrict src, size_t n);

// Copies n bytes from src to dst, handling overlapping regions safely. Returns dst.
void* memmove(void* dst, const void* src, size_t n);

// Fills the first n bytes of dst with (unsigned char)c. Returns dst.
void* memset(void* dst, int c, size_t n);

// Compares the first n bytes of s1 and s2 as unsigned char.
// Returns <0, 0, or >0 according to lexicographic ordering.
int memcmp(const void* s1, const void* s2, size_t n);

// Scans the first n bytes of s for (unsigned char)c. Returns match or NULL.
void* memchr(const void* s, int c, size_t n);


// ==============================================================================
// 1. LENGTH, COPY, CONCATENATION & COMPARISON
// ==============================================================================

// Returns the number of bytes preceding the terminating '\0' in s.
size_t strlen(const char* s);

// Returns the length of s capped at maxlen bytes (never reads past s + maxlen).
size_t strnlen(const char* s, size_t maxlen);

// Copies src (including '\0') to non-overlapping dst. Returns dst.
char* strcpy(char* restrict dst, const char* restrict src);

// Copies up to n bytes from src to dst, zero-padding the remainder.
// Note: dst is NOT NUL-terminated when strlen(src) >= n.
char* strncpy(char* restrict dst, const char* restrict src, size_t n);

// Appends src (including '\0') onto the end of dst. Returns dst.
char* strcat(char* restrict dst, const char* restrict src);

// Appends at most n bytes of src onto dst and always writes a trailing '\0'.
char* strncat(char* restrict dst, const char* restrict src, size_t n);

// Compares two NUL-terminated strings as unsigned char sequences.
int strcmp(const char* s1, const char* s2);

// Compares at most n bytes of s1 and s2, stopping at the first mismatch or '\0'.
int strncmp(const char* s1, const char* s2, size_t n);

// Compares strings using the active locale (equivalent to strcmp in "C" locale).
int strcoll(const char* s1, const char* s2);

// Transforms src into locale-collation form in dst (identity copy in "C" locale).
size_t strxfrm(char* restrict dst, const char* restrict src, size_t n);


// ==============================================================================
// 2. SEARCH & CHARACTER-SET SPAN OPERATIONS
// ==============================================================================

// Finds the first occurrence of (unsigned char)c in s (including '\0').
char* strchr(const char* s, int c);

// Finds the last occurrence of (unsigned char)c in s (including '\0').
char* strrchr(const char* s, int c);

// Returns the length of the initial segment of s consisting only of bytes in accept.
size_t strspn(const char* s, const char* accept);

// Returns the length of the initial segment of s containing no bytes from reject.
size_t strcspn(const char* s, const char* reject);

// Returns a pointer to the first byte in s that matches any byte in accept, or NULL.
char* strpbrk(const char* s, const char* accept);

// Finds the first occurrence of needle in haystack (empty needle returns haystack).
char* strstr(const char* haystack, const char* needle);


// ==============================================================================
// 3. TOKENIZATION
// ==============================================================================

// Reentrant delimiter-based tokenizer storing scan position in *saveptr.
// Mutates str in place by overwriting delimiters with '\0'.
char* strtok_r(char* restrict str, const char* restrict delim,
               char** restrict saveptr);

// Non-reentrant ISO C wrapper around strtok_r() using internal static state.
char* strtok(char* restrict str, const char* restrict delim);


// ==============================================================================
// 4. ERROR FORMATTING & HEAP DUPLICATION
// ==============================================================================

// Returns a static human-readable string describing errno code errnum.
char* strerror(int errnum);

// XSI/POSIX thread-safe error formatting: copies description into buf[0..buflen-1].
// Returns 0 on success, EINVAL for unknown errnum, or ERANGE if buf is too small.
int strerror_r(int errnum, char* buf, size_t buflen);

// Returns a newly malloc()-allocated duplicate of s, or NULL on OOM.
char* strdup(const char* s);

// Returns a newly malloc()-allocated copy of at most n bytes of s, NUL-terminated.
char* strndup(const char* s, size_t n);

#ifdef __cplusplus
}
#endif

#endif