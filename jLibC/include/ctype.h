// File: ./jLibC/include/ctype.h
// ==============================================================================
// jLibC Character Classification and Conversion Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C11/C17 ASCII character classification predicates
//              and case-conversion helpers for the default "C" locale.
//              Arguments MUST be representable as unsigned char or equal EOF.
// ==============================================================================

#ifndef JOS_JLIBC_CTYPE_H
#define JOS_JLIBC_CTYPE_H

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. CHARACTER CLASSIFICATION PREDICATES
// ==============================================================================
// Each predicate returns a non-zero value if the character belongs to the named
// class, and 0 otherwise. Passing a negative value other than EOF is undefined
// behavior; callers holding plain char should cast to (unsigned char).

// Returns non-zero for alphanumeric characters (isalpha(c) || isdigit(c)).
int isalnum(int c);

// Returns non-zero for alphabetic characters ('A'..'Z' or 'a'..'z').
int isalpha(int c);

// Returns non-zero for horizontal blank characters (' ' or '\t').
int isblank(int c);

// Returns non-zero for control characters (0x00..0x1F or 0x7F).
int iscntrl(int c);

// Returns non-zero for decimal digits ('0'..'9').
int isdigit(int c);

// Returns non-zero for any printable character except space (0x21..0x7E).
int isgraph(int c);

// Returns non-zero for lowercase ASCII letters ('a'..'z').
int islower(int c);

// Returns non-zero for any printable character including space (0x20..0x7E).
int isprint(int c);

// Returns non-zero for printable characters that are neither space nor alnum.
int ispunct(int c);

// Returns non-zero for whitespace (' ', '\f', '\n', '\r', '\t', '\v').
int isspace(int c);

// Returns non-zero for uppercase ASCII letters ('A'..'Z').
int isupper(int c);

// Returns non-zero for hexadecimal digits ('0'..'9', 'A'..'F', 'a'..'f').
int isxdigit(int c);


// ==============================================================================
// 1. CASE CONVERSION
// ==============================================================================

// Converts an uppercase ASCII letter to lowercase; returns c unchanged otherwise.
int tolower(int c);

// Converts a lowercase ASCII letter to uppercase; returns c unchanged otherwise.
int toupper(int c);


// ==============================================================================
// 2. POSIX / LEGACY ASCII EXTENSIONS
// ==============================================================================

// Returns non-zero if c fits in an unsigned 7-bit ASCII value (0x00..0x7F).
int isascii(int c);

// Clears all bits except the low 7 bits (c & 0x7F).
int toascii(int c);

#ifdef __cplusplus
}
#endif

#endif