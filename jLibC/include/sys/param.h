// File: ./jLibC/include/sys/param.h
// ==============================================================================
// jLibC System Parameters and Compatibility Macros Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Provides classic Unix/BSD path bounds and integer helper macros
//              aligned with jOS kernel limits.
// ==============================================================================

#ifndef JOS_JLIBC_SYS_PARAM_H
#define JOS_JLIBC_SYS_PARAM_H

#include <limits.h>
#include <stddef.h>
#include <sys/types.h>

// ==============================================================================
// 0. SYSTEM LIMITS
// ==============================================================================

// Number of bits in a byte.
#ifndef NBBY
#define NBBY           CHAR_BIT
#endif

// Maximum pathname length (matches SYS_PATH_MAX / FILENAME_MAX).
#ifndef MAXPATHLEN
#define MAXPATHLEN     256
#endif

// Maximum hostname length placeholder.
#ifndef MAXHOSTNAMELEN
#define MAXHOSTNAMELEN 64
#endif

// Standard block-device sector size.
#ifndef DEV_BSIZE
#define DEV_BSIZE      512
#endif


// ==============================================================================
// 1. ARITHMETIC & BITSET HELPER MACROS
// ==============================================================================

#ifndef MIN
#define MIN(a, b)      (((a) < (b)) ? (a) : (b))
#endif

#ifndef MAX
#define MAX(a, b)      (((a) > (b)) ? (a) : (b))
#endif

// Number of units of size y needed to cover x.
#ifndef howmany
#define howmany(x, y)  (((x) + ((y) - 1)) / (y))
#endif

// Rounds x up / down to a multiple of y.
#ifndef roundup
#define roundup(x, y)   ((((x) + ((y) - 1)) / (y)) * (y))
#endif

#ifndef rounddown
#define rounddown(x, y) (((x) / (y)) * (y))
#endif

// Classic BSD check: true when x is a power of two (evaluates true for x == 0).
#ifndef powerof2
#define powerof2(x)    ((((x) - 1) & (x)) == 0)
#endif

// Byte-array bitset manipulation helpers.
#ifndef setbit
#define setbit(a, i)   ((a)[(i) / NBBY] |= (unsigned char)(1U << ((i) % NBBY)))
#endif
#ifndef clrbit
#define clrbit(a, i)   ((a)[(i) / NBBY] &= (unsigned char)~(1U << ((i) % NBBY)))
#endif
#ifndef isset
#define isset(a, i)    (((a)[(i) / NBBY] & (1U << ((i) % NBBY))) != 0)
#endif
#ifndef isclr
#define isclr(a, i)    (((a)[(i) / NBBY] & (1U << ((i) % NBBY))) == 0)
#endif

#endif