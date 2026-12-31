// File: ./jLibC/src/locale/locale.c
// ==============================================================================
// jLibC Minimal C-Locale Implementation
// ==============================================================================

#include <locale.h>
#include <limits.h>
#include <string.h>

static char c_locale_name[] = "C";
static char c_decimal[]     = ".";
static char c_empty[]       = "";

static struct lconv c_lconv = {
    .decimal_point      = c_decimal,
    .thousands_sep      = c_empty,
    .grouping           = c_empty,
    .mon_decimal_point  = c_empty,
    .mon_thousands_sep  = c_empty,
    .mon_grouping       = c_empty,
    .positive_sign      = c_empty,
    .negative_sign      = c_empty,
    .currency_symbol    = c_empty,
    .int_curr_symbol    = c_empty,
    .frac_digits        = CHAR_MAX,
    .p_cs_precedes      = CHAR_MAX,
    .p_sep_by_space     = CHAR_MAX,
    .n_cs_precedes      = CHAR_MAX,
    .n_sep_by_space     = CHAR_MAX,
    .p_sign_posn        = CHAR_MAX,
    .n_sign_posn        = CHAR_MAX,
    .int_frac_digits    = CHAR_MAX,
    .int_p_cs_precedes  = CHAR_MAX,
    .int_p_sep_by_space = CHAR_MAX,
    .int_n_cs_precedes  = CHAR_MAX,
    .int_n_sep_by_space = CHAR_MAX,
    .int_p_sign_posn    = CHAR_MAX,
    .int_n_sign_posn    = CHAR_MAX,
};

char* setlocale(int category, const char* locale) {
    if (category < LC_ALL || category > LC_TIME) {
        return NULL;
    }
    if (locale == NULL || locale[0] == '\0' ||
        strcmp(locale, "C") == 0 || strcmp(locale, "POSIX") == 0) {
        return c_locale_name;
    }
    return NULL;
}

struct lconv* localeconv(void) {
    return &c_lconv;
}