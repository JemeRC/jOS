// File: ./jLibC/src/stdio/scanf.c
// ==============================================================================
// jLibC Formatted Input Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements vsscanf/sscanf/vfscanf/fscanf/vscanf/scanf over a
//              single-character pushback source abstraction. Supports assignment
//              suppression ('*'), field widths, length modifiers (hh, h, l, ll,
//              z, t, j), and conversions (d, i, u, o, x, X, p, c, s, [...], n, %).
//              Floating-point conversions are deferred until FPU context switch
//              support is active in user-space.
// ==============================================================================

#include "stdio_internal.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

// ==============================================================================
// 0. INPUT SOURCE ABSTRACTION
// ==============================================================================

typedef struct {
    FILE*       stream;
    const char* str_start;
    const char* str_cur;
    size_t      consumed;
} ScanSource;

static int src_get(ScanSource* s) {
    int ch = EOF;
    if (s->stream != NULL) {
        ch = fgetc(s->stream);
    } else if (*s->str_cur != '\0') {
        ch = (unsigned char)*s->str_cur++;
    }
    if (ch != EOF) {
        s->consumed++;
    }
    return ch;
}

static void src_unget(ScanSource* s, int ch) {
    if (ch == EOF) {
        return;
    }
    if (s->stream != NULL) {
        if (ungetc(ch, s->stream) != EOF) {
            s->consumed--;
        }
    } else if (s->str_cur > s->str_start) {
        s->str_cur--;
        s->consumed--;
    }
}

static void skip_ws(ScanSource* s) {
    for (;;) {
        int ch = src_get(s);
        if (ch == EOF) {
            return;
        }
        if (!isspace(ch)) {
            src_unget(s, ch);
            return;
        }
    }
}


// ==============================================================================
// 1. LENGTH MODIFIERS & DIGIT HELPERS
// ==============================================================================

typedef enum {
    SLEN_DEFAULT = 0,
    SLEN_HH,
    SLEN_H,
    SLEN_L,
    SLEN_LL,
    SLEN_Z,
    SLEN_T,
    SLEN_J
} ScanLen;

static int digit_value(int ch, unsigned int base) {
    int v = -1;
    if (ch >= '0' && ch <= '9')      { v = ch - '0'; }
    else if (ch >= 'a' && ch <= 'f') { v = ch - 'a' + 10; }
    else if (ch >= 'A' && ch <= 'F') { v = ch - 'A' + 10; }
    return (v >= 0 && (unsigned int)v < base) ? v : -1;
}

static void store_signed(va_list* ap, ScanLen len, intmax_t val) {
    switch (len) {
        case SLEN_HH: *va_arg(*ap, signed char*) = (signed char)val; break;
        case SLEN_H:  *va_arg(*ap, short*)       = (short)val;       break;
        case SLEN_L:  *va_arg(*ap, long*)        = (long)val;        break;
        case SLEN_LL: *va_arg(*ap, long long*)   = (long long)val;   break;
        case SLEN_Z:  *va_arg(*ap, ssize_t*)     = (ssize_t)val;     break;
        case SLEN_T:  *va_arg(*ap, ptrdiff_t*)   = (ptrdiff_t)val;   break;
        case SLEN_J:  *va_arg(*ap, intmax_t*)    = val;              break;
        default:      *va_arg(*ap, int*)         = (int)val;         break;
    }
}

static void store_unsigned(va_list* ap, ScanLen len, uintmax_t val) {
    switch (len) {
        case SLEN_HH: *va_arg(*ap, unsigned char*)      = (unsigned char)val;      break;
        case SLEN_H:  *va_arg(*ap, unsigned short*)     = (unsigned short)val;     break;
        case SLEN_L:  *va_arg(*ap, unsigned long*)      = (unsigned long)val;      break;
        case SLEN_LL: *va_arg(*ap, unsigned long long*) = (unsigned long long)val; break;
        case SLEN_Z:  *va_arg(*ap, size_t*)             = (size_t)val;             break;
        case SLEN_T:  *va_arg(*ap, size_t*)             = (size_t)val;             break;
        case SLEN_J:  *va_arg(*ap, uintmax_t*)          = val;                     break;
        default:      *va_arg(*ap, unsigned int*)       = (unsigned int)val;       break;
    }
}

static void build_scanset(unsigned char map[32], const char** fmt_ptr) {
    for (size_t i = 0U; i < 32U; i++) {
        map[i] = 0U;
    }

    const char* p      = *fmt_ptr;
    int         negate = 0;

    if (*p == '^') {
        negate = 1;
        p++;
    }

    int first = 1;
    while (*p != '\0' && (*p != ']' || first)) {
        first = 0;
        unsigned char c1 = (unsigned char)*p++;
        if (p[0] == '-' && p[1] != '\0' && p[1] != ']') {
            p++;
            unsigned char c2 = (unsigned char)*p++;
            unsigned char lo = (c1 <= c2) ? c1 : c2;
            unsigned char hi = (c1 <= c2) ? c2 : c1;
            for (unsigned int ch = lo; ch <= hi; ch++) {
                map[ch >> 3] |= (unsigned char)(1U << (ch & 7U));
            }
        } else {
            map[c1 >> 3] |= (unsigned char)(1U << (c1 & 7U));
        }
    }

    if (*p == ']') {
        p++;
    }
    if (negate) {
        for (size_t i = 0U; i < 32U; i++) {
            map[i] = (unsigned char)(~map[i]);
        }
    }
    *fmt_ptr = p;
}

static int in_scanset(const unsigned char map[32], unsigned char ch) {
    return (map[ch >> 3] & (unsigned char)(1U << (ch & 7U))) != 0U;
}


// ==============================================================================
// 2. CORE SCANNER
// ==============================================================================

static int scan_core(ScanSource* s, const char* fmt, va_list ap_in) {
    va_list ap;
    va_copy(ap, ap_in);

    int assigned = 0;
    int matched  = 0;

    while (*fmt != '\0') {
        if (isspace((unsigned char)*fmt)) {
            while (isspace((unsigned char)*fmt)) {
                fmt++;
            }
            skip_ws(s);
            continue;
        }

        if (*fmt != '%') {
            int ch = src_get(s);
            if (ch == EOF) {
                va_end(ap);
                return (matched || assigned > 0) ? assigned : EOF;
            }
            if (ch != (unsigned char)*fmt) {
                src_unget(s, ch);
                va_end(ap);
                return assigned;
            }
            matched = 1;
            fmt++;
            continue;
        }

        fmt++; // Skip '%'.

        int suppress = 0;
        if (*fmt == '*') {
            suppress = 1;
            fmt++;
        }

        size_t width = 0U;
        while (*fmt >= '0' && *fmt <= '9') {
            size_t d = (size_t)(*fmt++ - '0');
            if (width <= (SIZE_MAX - d) / 10U) {
                width = width * 10U + d;
            }
        }

        ScanLen len = SLEN_DEFAULT;
        if (fmt[0] == 'h' && fmt[1] == 'h') {
            len = SLEN_HH;
            fmt += 2;
        } else if (fmt[0] == 'h') {
            len = SLEN_H;
            fmt += 1;
        } else if (fmt[0] == 'l' && fmt[1] == 'l') {
            len = SLEN_LL;
            fmt += 2;
        } else if (fmt[0] == 'l') {
            len = SLEN_L;
            fmt += 1;
        } else if (fmt[0] == 'z') {
            len = SLEN_Z;
            fmt += 1;
        } else if (fmt[0] == 't') {
            len = SLEN_T;
            fmt += 1;
        } else if (fmt[0] == 'j') {
            len = SLEN_J;
            fmt += 1;
        }

        char conv = *fmt++;
        if (conv == '\0') {
            break;
        }

        if (conv == 'n') {
            matched = 1;
            if (!suppress) {
                store_signed(&ap, len, (intmax_t)s->consumed);
            }
            continue;
        }

        if (conv == '%') {
            skip_ws(s);
            int ch = src_get(s);
            if (ch == EOF) {
                va_end(ap);
                return (matched || assigned > 0) ? assigned : EOF;
            }
            if (ch != '%') {
                src_unget(s, ch);
                va_end(ap);
                return assigned;
            }
            matched = 1;
            continue;
        }

        if (conv == 'c') {
            size_t count = (width > 0U) ? width : 1U;
            char*  dst   = suppress ? NULL : va_arg(ap, char*);
            size_t readn = 0U;

            while (readn < count) {
                int ch = src_get(s);
                if (ch == EOF) {
                    if (readn == 0U) {
                        va_end(ap);
                        return (matched || assigned > 0) ? assigned : EOF;
                    }
                    va_end(ap);
                    return assigned;
                }
                if (dst != NULL) {
                    dst[readn] = (char)ch;
                }
                readn++;
            }
            matched = 1;
            if (!suppress) {
                assigned++;
            }
            continue;
        }

        if (conv == 's') {
            skip_ws(s);
            char*  dst   = suppress ? NULL : va_arg(ap, char*);
            size_t readn = 0U;

            while (width == 0U || readn < width) {
                int ch = src_get(s);
                if (ch == EOF) {
                    break;
                }
                if (isspace(ch)) {
                    src_unget(s, ch);
                    break;
                }
                if (dst != NULL) {
                    dst[readn] = (char)ch;
                }
                readn++;
            }
            if (readn == 0U) {
                va_end(ap);
                return (matched || assigned > 0) ? assigned : EOF;
            }
            if (dst != NULL) {
                dst[readn] = '\0';
            }
            matched = 1;
            if (!suppress) {
                assigned++;
            }
            continue;
        }

        if (conv == '[') {
            unsigned char map[32];
            build_scanset(map, &fmt);
            char*  dst   = suppress ? NULL : va_arg(ap, char*);
            size_t readn = 0U;

            while (width == 0U || readn < width) {
                int ch = src_get(s);
                if (ch == EOF) {
                    break;
                }
                if (!in_scanset(map, (unsigned char)ch)) {
                    src_unget(s, ch);
                    // A nonmatching byte is a matching failure, not EOF.
                    if (readn == 0U) {
                        va_end(ap);
                        return assigned;
                    }
                    break;
                }
                if (dst != NULL) {
                    dst[readn] = (char)ch;
                }
                readn++;
            }
            if (readn == 0U) {
                va_end(ap);
                return (matched || assigned > 0) ? assigned : EOF;
            }
            if (dst != NULL) {
                dst[readn] = '\0';
            }
            matched = 1;
            if (!suppress) {
                assigned++;
            }
            continue;
        }

        // Integer & pointer conversions: d, i, u, o, x, X, p.
        unsigned int base      = 10U;
        int          is_signed = 0;
        int          is_ptr    = 0;

        switch (conv) {
            case 'd': base = 10U; is_signed = 1; break;
            case 'i': base = 0U;  is_signed = 1; break;
            case 'u': base = 10U; break;
            case 'o': base = 8U;  break;
            case 'x':
            case 'X': base = 16U; break;
            case 'p': base = 16U; is_ptr = 1; break;
            default:
                va_end(ap);
                return assigned;
        }

        skip_ws(s);

        size_t    rem       = width;
        int       has_limit = (width > 0U);
        int       neg       = 0;
        int       got_digit = 0;
        uintmax_t acc       = 0U;

        int ch = src_get(s);
        if (ch == EOF) {
            va_end(ap);
            return (matched || assigned > 0) ? assigned : EOF;
        }

        if ((ch == '+' || ch == '-') && (!has_limit || rem > 0U)) {
            neg = (ch == '-');
            if (has_limit) {
                rem--;
            }
            ch = (!has_limit || rem > 0U) ? src_get(s) : EOF;
        }

        if ((base == 0U || base == 16U) && ch == '0' &&
            (!has_limit || rem > 0U)) {
            if (has_limit) {
                rem--;
            }
            int next = (!has_limit || rem > 0U) ? src_get(s) : EOF;
            if (next == 'x' || next == 'X') {
                base = 16U;
                if (has_limit) {
                    rem--;
                }
                ch = (!has_limit || rem > 0U) ? src_get(s) : EOF;
            } else {
                got_digit = 1;
                if (base == 0U) {
                    base = 8U;
                }
                ch = next;
            }
        } else if (base == 0U) {
            base = 10U;
        }

        while (ch != EOF) {
            int d = digit_value(ch, base);
            if (d < 0) {
                src_unget(s, ch);
                break;
            }
            got_digit = 1;
            acc       = acc * base + (uintmax_t)d;
            if (has_limit) {
                rem--;
                if (rem == 0U) {
                    break;
                }
            }
            ch = src_get(s);
        }

        if (!got_digit) {
            va_end(ap);
            return assigned;
        }

        matched = 1;
        if (!suppress) {
            if (is_ptr) {
                *va_arg(ap, void**) = (void*)(uintptr_t)(neg ? (0U - acc) : acc);
            } else if (is_signed) {
                intmax_t sval = neg ? (intmax_t)(0U - acc) : (intmax_t)acc;
                store_signed(&ap, len, sval);
            } else {
                uintmax_t uval = neg ? (0U - acc) : acc;
                store_unsigned(&ap, len, uval);
            }
            assigned++;
        }
    }

    va_end(ap);
    return assigned;
}


// ==============================================================================
// 3. PUBLIC SCANF FAMILY
// ==============================================================================

int vsscanf(const char* restrict str, const char* restrict format, va_list ap) {
    if (str == NULL || format == NULL) {
        errno = EINVAL;
        return EOF;
    }

    ScanSource src = {
        .stream    = NULL,
        .str_start = str,
        .str_cur   = str,
        .consumed  = 0U
    };
    return scan_core(&src, format, ap);
}

int sscanf(const char* restrict str, const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vsscanf(str, format, ap);
    va_end(ap);
    return rc;
}

int vfscanf(FILE* restrict stream, const char* restrict format, va_list ap) {
    if (stream == NULL || format == NULL) {
        errno = EINVAL;
        return EOF;
    }

    ScanSource src = {
        .stream    = stream,
        .str_start = NULL,
        .str_cur   = NULL,
        .consumed  = 0U
    };
    return scan_core(&src, format, ap);
}

int fscanf(FILE* restrict stream, const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vfscanf(stream, format, ap);
    va_end(ap);
    return rc;
}

int vscanf(const char* restrict format, va_list ap) {
    return vfscanf(stdin, format, ap);
}

int scanf(const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vscanf(format, ap);
    va_end(ap);
    return rc;
}
