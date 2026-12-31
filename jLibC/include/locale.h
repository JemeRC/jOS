// File: ./jLibC/include/locale.h
// ==============================================================================
// jLibC Localization Header
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Declares ISO C locale categories, formatting descriptor struct
//              lconv, setlocale(), and localeconv() for the C/POSIX locale.
// ==============================================================================

#ifndef JOS_JLIBC_LOCALE_H
#define JOS_JLIBC_LOCALE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// ==============================================================================
// 0. LOCALE CATEGORIES
// ==============================================================================

#define LC_ALL      0
#define LC_COLLATE  1
#define LC_CTYPE    2
#define LC_MONETARY 3
#define LC_NUMERIC  4
#define LC_TIME     5


// ==============================================================================
// 1. FORMATTING CONVENTIONS & API
// ==============================================================================

struct lconv {
    char* decimal_point;
    char* thousands_sep;
    char* grouping;
    char* mon_decimal_point;
    char* mon_thousands_sep;
    char* mon_grouping;
    char* positive_sign;
    char* negative_sign;
    char* currency_symbol;
    char* int_curr_symbol;
    char  frac_digits;
    char  p_cs_precedes;
    char  p_sep_by_space;
    char  n_cs_precedes;
    char  n_sep_by_space;
    char  p_sign_posn;
    char  n_sign_posn;
    char  int_frac_digits;
    char  int_p_cs_precedes;
    char  int_p_sep_by_space;
    char  int_n_cs_precedes;
    char  int_n_sep_by_space;
    char  int_p_sign_posn;
    char  int_n_sign_posn;
};

// Queries or selects a locale; accepts NULL, "", "C", or "POSIX".
char* setlocale(int category, const char* locale);

// Returns a pointer to the static C-locale formatting table.
struct lconv* localeconv(void);

#ifdef __cplusplus
}
#endif

#endif