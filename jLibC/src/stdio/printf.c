// File: ./jLibC/src/stdio/printf.c
// ==============================================================================
// jLibC Formatted Output Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements vsnprintf/snprintf/vsprintf/sprintf/vfprintf/fprintf/
//              vprintf/printf over a shared sink abstraction. Supports flags
//              (-, +, space, #, 0), width/precision (including '*'), length
//              modifiers (hh, h, l, ll, z, t, j), and conversions
//              (d, i, u, o, x, X, c, s, p, n, %). Floating-point formats are
//              deferred until user-space FPU/SSE/NEON context switching lands.
// ==============================================================================

#include "stdio_internal.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ==============================================================================
// 0. OUTPUT SINK ABSTRACTION
// ==============================================================================

typedef struct {
    FILE*  stream;
    char*  buf;
    size_t cap;
    size_t pos;
    size_t total;
    int    err;
} OutSink;

static void sink_write(OutSink* s, const char* data, size_t len) {
    if (s->err || len == 0U) {
        return;
    }

    if (s->stream != NULL) {
        if (fwrite(data, 1U, len, s->stream) != len) {
            s->err = 1;
        }
    } else if (s->buf != NULL && s->cap > 0U && s->pos < (s->cap - 1U)) {
        size_t space = (s->cap - 1U) - s->pos;
        size_t take  = (len < space) ? len : space;
        memcpy(s->buf + s->pos, data, take);
        s->pos += take;
    }

    if (len > (size_t)INT_MAX - s->total) {
        s->err = 1;
        errno  = EOVERFLOW;
    } else {
        s->total += len;
    }
}

static void sink_repeat(OutSink* s, char ch, size_t count) {
    if (s->err || count == 0U) return;
    if (count > (size_t)INT_MAX - s->total) {
        s->err = 1;
        errno = EOVERFLOW;
        return;
    }
    // snprintf counts the full padding, but only writes what fits.
    if (!s->stream) {
        if (s->buf && s->cap > 0U && s->pos < s->cap - 1U) {
            size_t space = s->cap - 1U - s->pos;
            size_t take = count < space ? count : space;
            memset(s->buf + s->pos, ch, take);
            s->pos += take;
        }
        s->total += count;
        return;
    }
    char pad[32];
    memset(pad, ch, sizeof(pad));
    while (!s->err && count > 0U) {
        size_t chunk = (count < sizeof(pad)) ? count : sizeof(pad);
        sink_write(s, pad, chunk);
        count -= chunk;
    }
}


// ==============================================================================
// 1. ARGUMENT LENGTH HELPERS & CORE FORMATTER
// ==============================================================================

typedef enum {
    LEN_DEFAULT = 0,
    LEN_HH,
    LEN_H,
    LEN_L,
    LEN_LL,
    LEN_Z,
    LEN_T,
    LEN_J
} LenMod;

#define FL_LEFT   (1U << 0)
#define FL_PLUS   (1U << 1)
#define FL_SPACE  (1U << 2)
#define FL_ALT    (1U << 3)
#define FL_ZERO   (1U << 4)

static intmax_t fetch_signed(va_list* ap, LenMod len) {
    switch (len) {
        case LEN_HH: return (signed char)va_arg(*ap, int);
        case LEN_H:  return (short)va_arg(*ap, int);
        case LEN_L:  return va_arg(*ap, long);
        case LEN_LL: return va_arg(*ap, long long);
        case LEN_Z:  return (intmax_t)va_arg(*ap, ssize_t);
        case LEN_T:  return (intmax_t)va_arg(*ap, ptrdiff_t);
        case LEN_J:  return va_arg(*ap, intmax_t);
        default:     return va_arg(*ap, int);
    }
}

static uintmax_t fetch_unsigned(va_list* ap, LenMod len) {
    switch (len) {
        case LEN_HH: return (unsigned char)va_arg(*ap, unsigned int);
        case LEN_H:  return (unsigned short)va_arg(*ap, unsigned int);
        case LEN_L:  return va_arg(*ap, unsigned long);
        case LEN_LL: return va_arg(*ap, unsigned long long);
        case LEN_Z:  return (uintmax_t)va_arg(*ap, size_t);
        case LEN_T:  return (uintmax_t)va_arg(*ap, size_t);
        case LEN_J:  return va_arg(*ap, uintmax_t);
        default:     return va_arg(*ap, unsigned int);
    }
}

static void store_count(va_list* ap, LenMod len, size_t total) {
    switch (len) {
        case LEN_HH: *va_arg(*ap, signed char*) = (signed char)total; break;
        case LEN_H:  *va_arg(*ap, short*)       = (short)total;       break;
        case LEN_L:  *va_arg(*ap, long*)        = (long)total;        break;
        case LEN_LL: *va_arg(*ap, long long*)   = (long long)total;   break;
        case LEN_Z:  *va_arg(*ap, ssize_t*)     = (ssize_t)total;     break;
        case LEN_T:  *va_arg(*ap, ptrdiff_t*)   = (ptrdiff_t)total;   break;
        case LEN_J:  *va_arg(*ap, intmax_t*)    = (intmax_t)total;    break;
        default:     *va_arg(*ap, int*)         = (int)total;         break;
    }
}

static void emit_integer(OutSink* s, uintmax_t val, unsigned int base,
                         int upper, const char* prefix, size_t prefix_len,
                         unsigned int flags, int width,
                         int has_prec, int prec) {
    const char* digits_tbl = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char        digits[64];
    size_t      ndigits = 0U;

    if (val == 0U && has_prec && prec == 0) {
        ndigits = 0U;
    } else if (val == 0U) {
        digits[ndigits++] = '0';
    } else {
        while (val > 0U) {
            digits[ndigits++] = digits_tbl[val % base];
            val /= base;
        }
    }

    size_t prec_zeros = 0U;
    if (has_prec && (size_t)prec > ndigits) {
        prec_zeros = (size_t)prec - ndigits;
    }

    // ISO C: %#o adds a leading '0' only if the first output digit is not
    // already '0'. Keeping has_prec untouched preserves %#04o zero-padding.
    if (base == 8U && (flags & FL_ALT) && prec_zeros == 0U &&
        (ndigits == 0U || digits[ndigits - 1U] != '0')) {
        prefix     = "0";
        prefix_len = 1U;
    }

    size_t core_len = prefix_len + prec_zeros + ndigits;
    size_t pad_len  = 0U;
    if (width > 0 && (size_t)width > core_len) {
        pad_len = (size_t)width - core_len;
    }

    int zero_pad = ((flags & FL_ZERO) != 0U) &&
                   ((flags & FL_LEFT) == 0U) && !has_prec;

    if (!(flags & FL_LEFT) && !zero_pad) {
        sink_repeat(s, ' ', pad_len);
    }
    if (prefix_len > 0U) {
        sink_write(s, prefix, prefix_len);
    }
    if (zero_pad) {
        sink_repeat(s, '0', pad_len);
    }
    sink_repeat(s, '0', prec_zeros);

    while (ndigits > 0U) {
        sink_write(s, &digits[--ndigits], 1U);
    }
    if (flags & FL_LEFT) {
        sink_repeat(s, ' ', pad_len);
    }
}

static int format_core(OutSink* s, const char* fmt, va_list ap_in) {
    va_list ap;
    va_copy(ap, ap_in);

    while (!s->err && *fmt != '\0') {
        if (*fmt != '%') {
            const char* start = fmt;
            while (*fmt != '\0' && *fmt != '%') {
                fmt++;
            }
            sink_write(s, start, (size_t)(fmt - start));
            continue;
        }

        const char* spec_start = fmt++;
        if (*fmt == '\0') {
            sink_write(s, spec_start, 1U);
            break;
        }

        // 1. Parse flags.
        unsigned int flags = 0U;
        for (;;) {
            if (*fmt == '-')      { flags |= FL_LEFT; }
            else if (*fmt == '+') { flags |= FL_PLUS; }
            else if (*fmt == ' ') { flags |= FL_SPACE; }
            else if (*fmt == '#') { flags |= FL_ALT; }
            else if (*fmt == '0') { flags |= FL_ZERO; }
            else { break; }
            fmt++;
        }

        // 2. Parse field width.
        int width = 0;
        if (*fmt == '*') {
            fmt++;
            int w = va_arg(ap, int);
            if (w < 0) {
                flags |= FL_LEFT;
                unsigned int uw = 0U - (unsigned int)w;
                if (uw > (unsigned int)INT_MAX) goto overflow;
                width = (int)uw;
            } else {
                width = w;
            }
        } else {
            while (*fmt >= '0' && *fmt <= '9') {
                int d = *fmt++ - '0';
                if (width > (INT_MAX - d) / 10) goto overflow;
                width = width * 10 + d;
            }
        }

        // 3. Parse precision.
        int has_prec = 0;
        int prec     = 0;
        if (*fmt == '.') {
            fmt++;
            has_prec = 1;
            if (*fmt == '*') {
                fmt++;
                int p = va_arg(ap, int);
                if (p < 0) {
                    has_prec = 0;
                } else {
                    prec = p;
                }
            } else {
                while (*fmt >= '0' && *fmt <= '9') {
                    int d = *fmt++ - '0';
                    if (prec > (INT_MAX - d) / 10) goto overflow;
                    prec = prec * 10 + d;
                }
            }
        }

        // 4. Parse length modifier.
        LenMod len = LEN_DEFAULT;
        if (fmt[0] == 'h' && fmt[1] == 'h') {
            len = LEN_HH;
            fmt += 2;
        } else if (fmt[0] == 'h') {
            len = LEN_H;
            fmt += 1;
        } else if (fmt[0] == 'l' && fmt[1] == 'l') {
            len = LEN_LL;
            fmt += 2;
        } else if (fmt[0] == 'l') {
            len = LEN_L;
            fmt += 1;
        } else if (fmt[0] == 'z') {
            len = LEN_Z;
            fmt += 1;
        } else if (fmt[0] == 't') {
            len = LEN_T;
            fmt += 1;
        } else if (fmt[0] == 'j') {
            len = LEN_J;
            fmt += 1;
        }

        char conv = *fmt++;
        switch (conv) {
            case '%':
                sink_write(s, "%", 1U);
                break;

            case 'd':
            case 'i': {
                intmax_t  sval   = fetch_signed(&ap, len);
                uintmax_t uval   = 0U;
                char      prefix = '\0';
                size_t    plen   = 0U;

                if (sval < 0) {
                    uval   = 0U - (uintmax_t)sval;
                    prefix = '-';
                    plen   = 1U;
                } else {
                    uval = (uintmax_t)sval;
                    if (flags & FL_PLUS) {
                        prefix = '+';
                        plen   = 1U;
                    } else if (flags & FL_SPACE) {
                        prefix = ' ';
                        plen   = 1U;
                    }
                }
                emit_integer(s, uval, 10U, 0, &prefix, plen,
                             flags, width, has_prec, prec);
                break;
            }

            case 'u': {
                uintmax_t uval = fetch_unsigned(&ap, len);
                emit_integer(s, uval, 10U, 0, "", 0U,
                             flags, width, has_prec, prec);
                break;
            }

            case 'o': {
                uintmax_t uval = fetch_unsigned(&ap, len);
                emit_integer(s, uval, 8U, 0, "", 0U,
                             flags, width, has_prec, prec);
                break;
            }

            case 'x':
            case 'X': {
                uintmax_t   uval  = fetch_unsigned(&ap, len);
                int         upper = (conv == 'X');
                const char* pfx   = "";
                size_t      plen  = 0U;
                if ((flags & FL_ALT) && uval != 0U) {
                    pfx  = upper ? "0X" : "0x";
                    plen = 2U;
                }
                emit_integer(s, uval, 16U, upper, pfx, plen,
                             flags, width, has_prec, prec);
                break;
            }

            case 'p': {
                void* p = va_arg(ap, void*);
                if (p == NULL) {
                    const char* nil_str = "(nil)";
                    size_t      slen    = 5U;
                    size_t      pad     = (width > (int)slen)
                                              ? (size_t)width - slen : 0U;
                    if (!(flags & FL_LEFT)) {
                        sink_repeat(s, ' ', pad);
                    }
                    sink_write(s, nil_str, slen);
                    if (flags & FL_LEFT) {
                        sink_repeat(s, ' ', pad);
                    }
                } else {
                    emit_integer(s, (uintmax_t)(uintptr_t)p, 16U, 0,
                                 "0x", 2U, flags, width, 0, 0);
                }
                break;
            }

            case 'c': {
                char   ch  = (char)(unsigned char)va_arg(ap, int);
                size_t pad = (width > 1) ? (size_t)(width - 1) : 0U;
                if (!(flags & FL_LEFT)) {
                    sink_repeat(s, ' ', pad);
                }
                sink_write(s, &ch, 1U);
                if (flags & FL_LEFT) {
                    sink_repeat(s, ' ', pad);
                }
                break;
            }

            case 's': {
                const char* str = va_arg(ap, const char*);
                if (str == NULL) {
                    str = "(null)";
                }
                size_t slen = has_prec ? strnlen(str, (size_t)prec)
                                       : strlen(str);
                size_t pad  = (width > 0 && (size_t)width > slen)
                                  ? (size_t)width - slen : 0U;
                if (!(flags & FL_LEFT)) {
                    sink_repeat(s, ' ', pad);
                }
                sink_write(s, str, slen);
                if (flags & FL_LEFT) {
                    sink_repeat(s, ' ', pad);
                }
                break;
            }

            case 'n':
                store_count(&ap, len, s->total);
                break;

            case '\0':
                fmt--;
                sink_write(s, spec_start, (size_t)(fmt - spec_start));
                break;

            default:
                sink_write(s, spec_start, (size_t)(fmt - spec_start));
                break;
        }
    }

    goto finish;
overflow:
    errno = EOVERFLOW;
    s->err = 1;
finish:
    va_end(ap);

    if (s->stream == NULL && s->buf != NULL && s->cap > 0U) {
        s->buf[s->pos] = '\0';
    }
    return s->err ? -1 : (int)s->total;
}


// ==============================================================================
// 2. PUBLIC PRINTF FAMILY
// ==============================================================================

int vsnprintf(char* restrict str, size_t size, const char* restrict format,
              va_list ap) {
    if (format == NULL || (size > 0U && str == NULL)) {
        errno = EINVAL;
        return -1;
    }

    OutSink sink = {
        .stream = NULL,
        .buf    = str,
        .cap    = size,
        .pos    = 0U,
        .total  = 0U,
        .err    = 0
    };
    return format_core(&sink, format, ap);
}

int snprintf(char* restrict str, size_t size, const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vsnprintf(str, size, format, ap);
    va_end(ap);
    return rc;
}

int vsprintf(char* restrict str, const char* restrict format, va_list ap) {
    return vsnprintf(str, SIZE_MAX, format, ap);
}

int sprintf(char* restrict str, const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vsprintf(str, format, ap);
    va_end(ap);
    return rc;
}

int vfprintf(FILE* restrict stream, const char* restrict format, va_list ap) {
    if (stream == NULL || format == NULL) {
        errno = EINVAL;
        return -1;
    }

    OutSink sink = {
        .stream = stream,
        .buf    = NULL,
        .cap    = 0U,
        .pos    = 0U,
        .total  = 0U,
        .err    = 0
    };
    return format_core(&sink, format, ap);
}

int fprintf(FILE* restrict stream, const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vfprintf(stream, format, ap);
    va_end(ap);
    return rc;
}

int vprintf(const char* restrict format, va_list ap) {
    return vfprintf(stdout, format, ap);
}

int printf(const char* restrict format, ...) {
    va_list ap;
    va_start(ap, format);
    int rc = vprintf(format, ap);
    va_end(ap);
    return rc;
}
