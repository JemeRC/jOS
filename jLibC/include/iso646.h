// File: ./jLibC/include/iso646.h
// ==============================================================================
// jLibC Alternative Operator Spellings Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Defines ISO C95 alternative keyword macros for logical and
//              bitwise operators. Inactive in C++, where they are keywords.
// ==============================================================================

#ifndef JOS_JLIBC_ISO646_H
#define JOS_JLIBC_ISO646_H

// ==============================================================================
// 0. ALTERNATIVE OPERATOR MACROS
// ==============================================================================

#ifndef __cplusplus
#define and    &&
#define and_eq &=
#define bitand &
#define bitor  |
#define compl  ~
#define not    !
#define not_eq !=
#define or     ||
#define or_eq  |=
#define xor    ^
#define xor_eq ^=
#endif

#endif