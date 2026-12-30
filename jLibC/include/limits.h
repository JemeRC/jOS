// File: ./jLibC/include/limits.h
// ==============================================================================
// jLibC Implementation Limits Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines freestanding integer range limits derived from GCC and
//              Clang built-in macros, plus locale and POSIX pipe bounds aligned
//              with jOS kernel constants.
// ==============================================================================

#ifndef JOS_JLIBC_LIMITS_H
#define JOS_JLIBC_LIMITS_H

// ==============================================================================
// 0. CHARACTER TYPE LIMITS
// ==============================================================================

// Number of bits in a byte (char).
#define CHAR_BIT   __CHAR_BIT__

// Range of signed char.
#define SCHAR_MAX  __SCHAR_MAX__
#define SCHAR_MIN  (-SCHAR_MAX - 1)

// Maximum value of unsigned char.
#define UCHAR_MAX  (SCHAR_MAX * 2 + 1)

// Range of plain char (signedness follows target ABI / -funsigned-char).
#ifdef __CHAR_UNSIGNED__
#define CHAR_MIN   0
#define CHAR_MAX   UCHAR_MAX
#else
#define CHAR_MIN   SCHAR_MIN
#define CHAR_MAX   SCHAR_MAX
#endif


// ==============================================================================
// 1. INTEGER TYPE LIMITS
// ==============================================================================

// Range of short / unsigned short.
#define SHRT_MAX   __SHRT_MAX__
#define SHRT_MIN   (-SHRT_MAX - 1)
#define USHRT_MAX  (SHRT_MAX * 2 + 1)

// Range of int / unsigned int.
#define INT_MAX    __INT_MAX__
#define INT_MIN    (-INT_MAX - 1)
#define UINT_MAX   (INT_MAX * 2U + 1U)

// Range of long / unsigned long.
#define LONG_MAX   __LONG_MAX__
#define LONG_MIN   (-LONG_MAX - 1L)
#define ULONG_MAX  (LONG_MAX * 2UL + 1UL)

// Range of long long / unsigned long long.
#define LLONG_MAX  __LONG_LONG_MAX__
#define LLONG_MIN  (-LLONG_MAX - 1LL)
#define ULLONG_MAX (LLONG_MAX * 2ULL + 1ULL)


// ==============================================================================
// 2. LOCALE & SYSTEM LIMITS
// ==============================================================================

// Maximum bytes in a multibyte character (single-byte C locale only).
#define MB_LEN_MAX 1

// Maximum atomic write size to a pipe (matches SYS_PIPE_BUF in syscall_abi.h).
#define PIPE_BUF   256

#endif