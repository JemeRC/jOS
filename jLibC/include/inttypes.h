// File: ./jLibC/include/inttypes.h
// ==============================================================================
// jLibC Format Conversion of Integer Types Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C11/C17 printf/scanf format specifier macros
//              (PRI* / SCN*) for the LP64 jOS ABI, imaxdiv_t, and
//              greatest-width integer arithmetic and conversion routines.
// ==============================================================================

#ifndef JOS_JLIBC_INTTYPES_H
#define JOS_JLIBC_INTTYPES_H

#include <stdint.h>
#include <stddef.h>

// ==============================================================================
// 0. ABI VALIDATION & INTERNAL LENGTH-MODIFIER PREFIXES
// ==============================================================================

// All current jOS user targets use LP64; fast-width integer mappings may vary
// by compiler and are deduced directly from <stdint.h> limits below.
#if __SIZEOF_LONG__ != 8 || __SIZEOF_POINTER__ != 8
#error "Unsupported jOS integer format ABI"
#endif

// Format length modifier for int_fast8_t / uint_fast8_t.
#if INT_FAST8_MAX == INT64_MAX
    #define __JLIBC_FAST8  "l"
#elif INT_FAST8_MAX == INT32_MAX
    #define __JLIBC_FAST8  ""
#elif INT_FAST8_MAX == INT16_MAX
    #define __JLIBC_FAST8  "h"
#else
    #define __JLIBC_FAST8  "hh"
#endif

// Format length modifier for int_fast16_t / uint_fast16_t.
#if INT_FAST16_MAX == INT64_MAX
    #define __JLIBC_FAST16 "l"
#elif INT_FAST16_MAX == INT32_MAX
    #define __JLIBC_FAST16 ""
#elif INT_FAST16_MAX == INT16_MAX
    #define __JLIBC_FAST16 "h"
#else
    #define __JLIBC_FAST16 "hh"
#endif

// Format length modifier for int_fast32_t / uint_fast32_t.
#if INT_FAST32_MAX == INT64_MAX
    #define __JLIBC_FAST32 "l"
#elif INT_FAST32_MAX == INT32_MAX
    #define __JLIBC_FAST32 ""
#elif INT_FAST32_MAX == INT16_MAX
    #define __JLIBC_FAST32 "h"
#else
    #define __JLIBC_FAST32 "hh"
#endif


// ==============================================================================
// 1. EXACT-WIDTH FORMAT MACROS (PRI* / SCN*)
// ==============================================================================

// 8-bit exact-width integers.
#define PRId8        "hhd"
#define PRIi8        "hhi"
#define PRIo8        "hho"
#define PRIu8        "hhu"
#define PRIx8        "hhx"
#define PRIX8        "hhX"
#define SCNd8        "hhd"
#define SCNi8        "hhi"
#define SCNo8        "hho"
#define SCNu8        "hhu"
#define SCNx8        "hhx"

// 16-bit exact-width integers.
#define PRId16       "hd"
#define PRIi16       "hi"
#define PRIo16       "ho"
#define PRIu16       "hu"
#define PRIx16       "hx"
#define PRIX16       "hX"
#define SCNd16       "hd"
#define SCNi16       "hi"
#define SCNo16       "ho"
#define SCNu16       "hu"
#define SCNx16       "hx"

// 32-bit exact-width integers.
#define PRId32       "d"
#define PRIi32       "i"
#define PRIo32       "o"
#define PRIu32       "u"
#define PRIx32       "x"
#define PRIX32       "X"
#define SCNd32       "d"
#define SCNi32       "i"
#define SCNo32       "o"
#define SCNu32       "u"
#define SCNx32       "x"

// 64-bit exact-width integers (LP64 long).
#define PRId64       "ld"
#define PRIi64       "li"
#define PRIo64       "lo"
#define PRIu64       "lu"
#define PRIx64       "lx"
#define PRIX64       "lX"
#define SCNd64       "ld"
#define SCNi64       "li"
#define SCNo64       "lo"
#define SCNu64       "lu"
#define SCNx64       "lx"


// ==============================================================================
// 2. MINIMUM-WIDTH FORMAT MACROS (LEAST*)
// ==============================================================================

// At least 8-bit integers.
#define PRIdLEAST8   "hhd"
#define PRIiLEAST8   "hhi"
#define PRIoLEAST8   "hho"
#define PRIuLEAST8   "hhu"
#define PRIxLEAST8   "hhx"
#define PRIXLEAST8   "hhX"
#define SCNdLEAST8   "hhd"
#define SCNiLEAST8   "hhi"
#define SCNoLEAST8   "hho"
#define SCNuLEAST8   "hhu"
#define SCNxLEAST8   "hhx"

// At least 16-bit integers.
#define PRIdLEAST16  "hd"
#define PRIiLEAST16  "hi"
#define PRIoLEAST16  "ho"
#define PRIuLEAST16  "hu"
#define PRIxLEAST16  "hx"
#define PRIXLEAST16  "hX"
#define SCNdLEAST16  "hd"
#define SCNiLEAST16  "hi"
#define SCNoLEAST16  "ho"
#define SCNuLEAST16  "hu"
#define SCNxLEAST16  "hx"

// At least 32-bit integers.
#define PRIdLEAST32  "d"
#define PRIiLEAST32  "i"
#define PRIoLEAST32  "o"
#define PRIuLEAST32  "u"
#define PRIxLEAST32  "x"
#define PRIXLEAST32  "X"
#define SCNdLEAST32  "d"
#define SCNiLEAST32  "i"
#define SCNoLEAST32  "o"
#define SCNuLEAST32  "u"
#define SCNxLEAST32  "x"

// At least 64-bit integers.
#define PRIdLEAST64  "ld"
#define PRIiLEAST64  "li"
#define PRIoLEAST64  "lo"
#define PRIuLEAST64  "lu"
#define PRIxLEAST64  "lx"
#define PRIXLEAST64  "lX"
#define SCNdLEAST64  "ld"
#define SCNiLEAST64  "li"
#define SCNoLEAST64  "lo"
#define SCNuLEAST64  "lu"
#define SCNxLEAST64  "lx"


// ==============================================================================
// 3. FASTEST MINIMUM-WIDTH FORMAT MACROS (FAST*)
// ==============================================================================

// Fastest at least 8-bit integers.
#define PRIdFAST8    __JLIBC_FAST8 "d"
#define PRIiFAST8    __JLIBC_FAST8 "i"
#define PRIoFAST8    __JLIBC_FAST8 "o"
#define PRIuFAST8    __JLIBC_FAST8 "u"
#define PRIxFAST8    __JLIBC_FAST8 "x"
#define PRIXFAST8    __JLIBC_FAST8 "X"
#define SCNdFAST8    __JLIBC_FAST8 "d"
#define SCNiFAST8    __JLIBC_FAST8 "i"
#define SCNoFAST8    __JLIBC_FAST8 "o"
#define SCNuFAST8    __JLIBC_FAST8 "u"
#define SCNxFAST8    __JLIBC_FAST8 "x"

// Fastest at least 16-bit integers.
#define PRIdFAST16   __JLIBC_FAST16 "d"
#define PRIiFAST16   __JLIBC_FAST16 "i"
#define PRIoFAST16   __JLIBC_FAST16 "o"
#define PRIuFAST16   __JLIBC_FAST16 "u"
#define PRIxFAST16   __JLIBC_FAST16 "x"
#define PRIXFAST16   __JLIBC_FAST16 "X"
#define SCNdFAST16   __JLIBC_FAST16 "d"
#define SCNiFAST16   __JLIBC_FAST16 "i"
#define SCNoFAST16   __JLIBC_FAST16 "o"
#define SCNuFAST16   __JLIBC_FAST16 "u"
#define SCNxFAST16   __JLIBC_FAST16 "x"

// Fastest at least 32-bit integers.
#define PRIdFAST32   __JLIBC_FAST32 "d"
#define PRIiFAST32   __JLIBC_FAST32 "i"
#define PRIoFAST32   __JLIBC_FAST32 "o"
#define PRIuFAST32   __JLIBC_FAST32 "u"
#define PRIxFAST32   __JLIBC_FAST32 "x"
#define PRIXFAST32   __JLIBC_FAST32 "X"
#define SCNdFAST32   __JLIBC_FAST32 "d"
#define SCNiFAST32   __JLIBC_FAST32 "i"
#define SCNoFAST32   __JLIBC_FAST32 "o"
#define SCNuFAST32   __JLIBC_FAST32 "u"
#define SCNxFAST32   __JLIBC_FAST32 "x"

// Fastest at least 64-bit integers.
#define PRIdFAST64   "ld"
#define PRIiFAST64   "li"
#define PRIoFAST64   "lo"
#define PRIuFAST64   "lu"
#define PRIxFAST64   "lx"
#define PRIXFAST64   "lX"
#define SCNdFAST64   "ld"
#define SCNiFAST64   "li"
#define SCNoFAST64   "lo"
#define SCNuFAST64   "lu"
#define SCNxFAST64   "lx"


// ==============================================================================
// 4. GREATEST-WIDTH & POINTER FORMAT MACROS (MAX / PTR)
// ==============================================================================

// Greatest-width integer types (intmax_t / uintmax_t).
#define PRIdMAX      "jd"
#define PRIiMAX      "ji"
#define PRIoMAX      "jo"
#define PRIuMAX      "ju"
#define PRIxMAX      "jx"
#define PRIXMAX      "jX"
#define SCNdMAX      "jd"
#define SCNiMAX      "ji"
#define SCNoMAX      "jo"
#define SCNuMAX      "ju"
#define SCNxMAX      "jx"

// Pointer-sized integer types (intptr_t / uintptr_t).
#define PRIdPTR      "ld"
#define PRIiPTR      "li"
#define PRIoPTR      "lo"
#define PRIuPTR      "lu"
#define PRIxPTR      "lx"
#define PRIXPTR      "lX"
#define SCNdPTR      "ld"
#define SCNiPTR      "li"
#define SCNoPTR      "lo"
#define SCNuPTR      "lu"
#define SCNxPTR      "lx"


// ==============================================================================
// 5. GREATEST-WIDTH INTEGER TYPES & FUNCTIONS
// ==============================================================================

#ifdef __cplusplus
extern "C" {
#endif

// Quotient and remainder returned by imaxdiv().
typedef struct {
    intmax_t quot;
    intmax_t rem;
} imaxdiv_t;

// Returns the absolute value of value (undefined if value == INTMAX_MIN).
intmax_t imaxabs(intmax_t value);

// Computes quotient and remainder of numer / denom in a single operation.
imaxdiv_t imaxdiv(intmax_t numer, intmax_t denom);

// Converts the initial portion of s to intmax_t using base (0 or 2..36).
// Sets errno = ERANGE on overflow/underflow and stores stop pointer in *end.
intmax_t strtoimax(const char* s, char** end, int base);

// Converts the initial portion of s to uintmax_t using base (0 or 2..36).
// Sets errno = ERANGE on overflow and stores stop pointer in *end.
uintmax_t strtoumax(const char* s, char** end, int base);

// Wide-character counterpart of strtoimax() (declared per ISO C 7.8.2).
intmax_t wcstoimax(const wchar_t* s, wchar_t** end, int base);

// Wide-character counterpart of strtoumax() (declared per ISO C 7.8.2).
uintmax_t wcstoumax(const wchar_t* s, wchar_t** end, int base);

#ifdef __cplusplus
}
#endif

#endif