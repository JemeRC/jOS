// File: ./jLibC/src/ctype/ctype.c
// ==============================================================================
// jLibC Character Classification and Conversion Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Table-driven ISO C11/C17 ASCII classification and case helpers
//              for the default "C" locale. Zero external or syscall dependencies.
// ==============================================================================

#include <ctype.h>
#include <stdint.h>

// ==============================================================================
// 0. CLASSIFICATION BITMASKS & 256-BYTE ASCII TABLE
// ==============================================================================

#define CT_UPPER   0x0001U  // 'A'..'Z'
#define CT_LOWER   0x0002U  // 'a'..'z'
#define CT_DIGIT   0x0004U  // '0'..'9'
#define CT_XDIGIT  0x0008U  // '0'..'9', 'A'..'F', 'a'..'f'
#define CT_SPACE   0x0010U  // ' ', '\f', '\n', '\r', '\t', '\v'
#define CT_BLANK   0x0020U  // ' ', '\t'
#define CT_CNTRL   0x0040U  // 0x00..0x1F, 0x7F
#define CT_PUNCT   0x0080U  // Printable non-space, non-alphanumeric ASCII
#define CT_GRAPH   0x0100U  // 0x21..0x7E (printable excluding space)
#define CT_PRINT   0x0200U  // 0x20..0x7E (printable including space)

// Short local aliases to keep the lookup table compact and readable.
#define K_CT  (CT_CNTRL)
#define K_TB  (CT_CNTRL | CT_SPACE | CT_BLANK)
#define K_WS  (CT_CNTRL | CT_SPACE)
#define K_SP  (CT_SPACE | CT_BLANK | CT_PRINT)
#define K_PU  (CT_PUNCT | CT_GRAPH | CT_PRINT)
#define K_DX  (CT_DIGIT | CT_XDIGIT | CT_GRAPH | CT_PRINT)
#define K_UX  (CT_UPPER | CT_XDIGIT | CT_GRAPH | CT_PRINT)
#define K_UP  (CT_UPPER | CT_GRAPH | CT_PRINT)
#define K_LX  (CT_LOWER | CT_XDIGIT | CT_GRAPH | CT_PRINT)
#define K_LO  (CT_LOWER | CT_GRAPH | CT_PRINT)

// Indices 0x80..0xFF are zero-initialized (non-ASCII bytes classify as 0).
static const uint16_t g_ctype_table[256] = {
    /* 0x00 */ K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT,
    /* 0x08 */ K_CT, K_TB, K_WS, K_WS, K_WS, K_WS, K_CT, K_CT,
    /* 0x10 */ K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT,
    /* 0x18 */ K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT, K_CT,
    /* 0x20 */ K_SP, K_PU, K_PU, K_PU, K_PU, K_PU, K_PU, K_PU,
    /* 0x28 */ K_PU, K_PU, K_PU, K_PU, K_PU, K_PU, K_PU, K_PU,
    /* 0x30 */ K_DX, K_DX, K_DX, K_DX, K_DX, K_DX, K_DX, K_DX,
    /* 0x38 */ K_DX, K_DX, K_PU, K_PU, K_PU, K_PU, K_PU, K_PU,
    /* 0x40 */ K_PU, K_UX, K_UX, K_UX, K_UX, K_UX, K_UX, K_UP,
    /* 0x48 */ K_UP, K_UP, K_UP, K_UP, K_UP, K_UP, K_UP, K_UP,
    /* 0x50 */ K_UP, K_UP, K_UP, K_UP, K_UP, K_UP, K_UP, K_UP,
    /* 0x58 */ K_UP, K_UP, K_UP, K_PU, K_PU, K_PU, K_PU, K_PU,
    /* 0x60 */ K_PU, K_LX, K_LX, K_LX, K_LX, K_LX, K_LX, K_LO,
    /* 0x68 */ K_LO, K_LO, K_LO, K_LO, K_LO, K_LO, K_LO, K_LO,
    /* 0x70 */ K_LO, K_LO, K_LO, K_LO, K_LO, K_LO, K_LO, K_LO,
    /* 0x78 */ K_LO, K_LO, K_LO, K_PU, K_PU, K_PU, K_PU, K_CT
};

#undef K_CT
#undef K_TB
#undef K_WS
#undef K_SP
#undef K_PU
#undef K_DX
#undef K_UX
#undef K_UP
#undef K_LX
#undef K_LO

// Bounds-safe lookup; EOF (-1) and out-of-range values yield 0.
static inline uint16_t ctype_flags(int c) {
    if ((unsigned int)c > 0xFFU) {
        return 0U;
    }
    return g_ctype_table[c];
}


// ==============================================================================
// 1. CHARACTER CLASSIFICATION PREDICATES
// ==============================================================================

int isalnum(int c) {
    return (ctype_flags(c) & (CT_UPPER | CT_LOWER | CT_DIGIT)) != 0U;
}

int isalpha(int c) {
    return (ctype_flags(c) & (CT_UPPER | CT_LOWER)) != 0U;
}

int isblank(int c) {
    return (ctype_flags(c) & CT_BLANK) != 0U;
}

int iscntrl(int c) {
    return (ctype_flags(c) & CT_CNTRL) != 0U;
}

int isdigit(int c) {
    return (ctype_flags(c) & CT_DIGIT) != 0U;
}

int isgraph(int c) {
    return (ctype_flags(c) & CT_GRAPH) != 0U;
}

int islower(int c) {
    return (ctype_flags(c) & CT_LOWER) != 0U;
}

int isprint(int c) {
    return (ctype_flags(c) & CT_PRINT) != 0U;
}

int ispunct(int c) {
    return (ctype_flags(c) & CT_PUNCT) != 0U;
}

int isspace(int c) {
    return (ctype_flags(c) & CT_SPACE) != 0U;
}

int isupper(int c) {
    return (ctype_flags(c) & CT_UPPER) != 0U;
}

int isxdigit(int c) {
    return (ctype_flags(c) & CT_XDIGIT) != 0U;
}


// ==============================================================================
// 2. CASE CONVERSION
// ==============================================================================

int tolower(int c) {
    return isupper(c) ? (c + ('a' - 'A')) : c;
}

int toupper(int c) {
    return islower(c) ? (c - ('a' - 'A')) : c;
}


// ==============================================================================
// 3. POSIX / LEGACY ASCII EXTENSIONS
// ==============================================================================

int isascii(int c) {
    return (unsigned int)c <= 0x7FU;
}

int toascii(int c) {
    return c & 0x7F;
}