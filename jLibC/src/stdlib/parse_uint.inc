// Included for both byte and wide strings in the C locale.
static unsigned long long PARSE_UINT(const CHAR_TYPE* nptr, CHAR_TYPE** endptr,
                                          int base,
                                          unsigned long long max_pos,
                                          unsigned long long max_neg,
                                          int* out_neg, int* out_overflow,
                                          int* out_any) {
    *out_neg      = 0;
    *out_overflow = 0;
    *out_any      = 0;

    if (nptr == NULL) {
        if (endptr != NULL) {
            *endptr = NULL;
        }
        return 0ULL;
    }

    if (base != 0 && (base < 2 || base > 36)) {
        errno = EINVAL;
        if (endptr != NULL) {
            *endptr = (CHAR_TYPE*)(uintptr_t)nptr;
        }
        return 0ULL;
    }

    const CHAR_TYPE* p = nptr;
    while ((*p == ' ' || (*p >= 9 && *p <= 13))) {
        p++;
    }

    int neg = 0;
    if (*p == '+') {
        p++;
    } else if (*p == '-') {
        neg = 1;
        p++;
    }

    // Handle optional "0x"/"0X" and leading "0" prefixes according to base.
    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X') && digit_value(p[2], 16) >= 0) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }

    unsigned long long ubase    = (unsigned long long)base;
    unsigned long long limit    = neg ? max_neg : max_pos;
    unsigned long long cutoff   = limit / ubase;
    unsigned long long cutlim   = limit % ubase;
    unsigned long long acc      = 0ULL;
    int                any      = 0;
    int                overflow = 0;

    for (;;) {
        int d = digit_value(*p, base);
        if (d < 0) {
            break;
        }
        any = 1;
        if (overflow || acc > cutoff ||
            (acc == cutoff && (unsigned long long)d > cutlim)) {
            overflow = 1;
        } else {
            acc = (acc * ubase) + (unsigned long long)d;
        }
        p++;
    }

    if (endptr != NULL) {
        *endptr = (CHAR_TYPE*)(uintptr_t)(any ? p : nptr);
    }

    *out_neg      = neg;
    *out_overflow = overflow;
    *out_any      = any;
    return acc;
}
#undef CHAR_TYPE
#undef PARSE_UINT
