// File: ./src/kernel/lib/kprintf.c
// ==============================================================================
// jOS Kernel Formatted Output Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Minimal, zero-allocation implementation of kvprintf() and kprintf()
//              targeting a console or a bounded buffer. Uses small stack buffers so
//              formatted logging works before any kernel heap exists.
// ==============================================================================

#include <lib/kprintf.h>
#include <lib/console.h>
#include <arch/cpu.h>
#include <bootinfo.h>


// ==============================================================================
// 0. NUMERIC FORMATTING HELPERS
// ==============================================================================
// Digits are extracted least-significant first via repeated modulo/division
// into a 32-byte stack buffer (enough for any 64-bit integer in base 10 or 16),
// then emitted in reverse order so the number prints normally left-to-right.

typedef struct {
    char* buf;
    size_t capacity;
    size_t used;
} Output;

// A null sink selects the console. A buffer always reserves space for NUL.
static void emit(Output* out, char c) {
    if (!out) console_putc(c);
    else if (out->used + 1 < out->capacity) out->buf[out->used++] = c;
}

static void emit_string(Output* out, const char* s) {
    while (*s) emit(out, *s++);
}

// Emits 'count' copies of a padding character ('0' or ' ') before a value.
static void print_padding(Output* out, char pad_char, UINT32 count) {
    while (count--) {
        emit(out, pad_char);
    }
}

// Formats an unsigned 64-bit integer in the given base (10 or 16), optionally
// left-padded with spaces or zeros to reach the requested minimum width.
static void print_unsigned(Output* out, UINT64 val, UINT32 base, int uppercase, UINT32 width, int pad_zero) {
    const char* digits = uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[32];
    UINT32 len = 0;

    // Special-case 0 so at least one digit is emitted (the loop below would emit none).
    if (val == 0) {
        buf[len++] = '0';
    } else {
        while (val > 0) {
            buf[len++] = digits[val % base];
            val /= base;
        }
    }

    // Pad on the left before printing digits in reverse (most-significant first).
    if (width > len) {
        print_padding(out, pad_zero ? '0' : ' ', width - len);
    }
    while (len > 0) {
        emit(out, buf[--len]);
    }
}

// Formats a signed 64-bit integer in base 10, handling negative signs cleanly
// for both zero-padding ("-0042") and space-padding ("  -42").
static void print_signed(Output* out, long long val, UINT32 width, int pad_zero) {
    if (val < 0) {
        // Compute two's-complement magnitude in unsigned arithmetic to avoid
        // undefined behavior when negating INT64_MIN (-9223372036854775808).
        UINT64 uval = ~(UINT64)val + 1ULL;

        // With zero padding, '-' must precede the zeros ("-0005", not "000-5").
        if (pad_zero) {
            emit(out, '-');
            print_unsigned(out, uval, 10, 0, (width > 0) ? (width - 1) : 0, 1);
            return;
        }

        // With space padding, spaces must precede '-' ("   -5", not "-   5").
        // uval is strictly > 0 because val < 0, so the loop emits at least one digit.
        const char* digits = "0123456789";
        char buf[32];
        UINT32 len = 0;
        while (uval > 0) {
            buf[len++] = digits[uval % 10];
            uval /= 10;
        }
        if (width > (len + 1)) {
            print_padding(out, ' ', width - (len + 1));
        }
        emit(out, '-');
        while (len > 0) {
            emit(out, buf[--len]);
        }
        return;
    }

    print_unsigned(out, (UINT64)val, 10, 0, width, pad_zero);
}


// ==============================================================================
// 1. FORMAT STRING PARSER
// ==============================================================================

// Walks the format string character by character, interpreting conversion
// sequences of the form: %[0][width][l|ll]<specifier>.
// Supported specifiers: %%, %c, %s, %d, %i, %u, %x, %X, %p.
static void format(Output* out, const char* fmt, va_list ap) {
    if (!fmt) return;
    while (*fmt) {
        // Plain literal characters pass straight through to the console.
        if (*fmt != '%') {
            emit(out, *fmt++);
            continue;
        }

        // Consume the leading '%'.
        fmt++;

        // Guard against a lone trailing '%' at the end of the format string.
        if (*fmt == '\0') break;

        // Escaped "%%" prints a literal percent sign without consuming an argument.
        if (*fmt == '%') {
            emit(out, '%');
            fmt++;
            continue;
        }

        // Optional '0' flag selects zero padding instead of space padding.
        int pad_zero = 0;
        if (*fmt == '0') {
            pad_zero = 1;
            fmt++;
        }

        // Optional decimal minimum field width (for example: %016llx, %4u).
        UINT32 width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = (width * 10U) + (UINT32)(*fmt - '0');
            fmt++;
        }

        // Optional length modifier: 0 = int, 1 = long ('l'), 2 = long long ('ll').
        int length = 0;
        if (*fmt == 'l') {
            length = 1;
            fmt++;
            if (*fmt == 'l') {
                length = 2;
                fmt++;
            }
        }

        // Dispatch on the conversion specifier byte.
        if (!*fmt) break;
        char spec = *fmt++;
        switch (spec) {
            case 'c': {
                // C default argument promotions widen char to int in variadic calls.
                char c = (char)va_arg(ap, int);
                emit(out, c);
                break;
            }
            case 's': {
                // Print a safe marker instead of dereferencing NULL strings.
                const char* s = va_arg(ap, const char*);
                emit_string(out, s ? s : "(null)");
                break;
            }
            case 'd':
            case 'i': {
                long long v;
                if (length == 2)      v = va_arg(ap, long long);
                else if (length == 1) v = (long long)va_arg(ap, long);
                else                  v = (long long)va_arg(ap, int);
                print_signed(out, v, width, pad_zero);
                break;
            }
            case 'u': {
                UINT64 v;
                if (length == 2)      v = va_arg(ap, unsigned long long);
                else if (length == 1) v = (UINT64)va_arg(ap, unsigned long);
                else                  v = (UINT64)va_arg(ap, unsigned int);
                print_unsigned(out, v, 10, 0, width, pad_zero);
                break;
            }
            case 'x':
            case 'X': {
                UINT64 v;
                if (length == 2)      v = va_arg(ap, unsigned long long);
                else if (length == 1) v = (UINT64)va_arg(ap, unsigned long);
                else                  v = (UINT64)va_arg(ap, unsigned int);
                print_unsigned(out, v, 16, (spec == 'X'), width, pad_zero);
                break;
            }
            case 'p': {
                // Always format 64-bit pointers as fixed-width 0x + 16 hex digits.
                UINT64 addr = (UINT64)(unsigned long)va_arg(ap, void*);
                emit_string(out, "0x");
                print_unsigned(out, addr, 16, 0, 16, 1);
                break;
            }
            default: {
                // Echo unrecognized specifiers verbatim so mistakes stand out in logs.
                emit(out, '%');
                emit(out, spec);
                break;
            }
        }
    }
}

size_t kvformat(char* buf, size_t capacity, const char* fmt, va_list ap) {
    if (!buf || !capacity) return 0;
    Output out = { buf, capacity, 0 };
    format(&out, fmt, ap);
    buf[out.used] = 0;
    return out.used;
}

size_t kformat(char* buf, size_t capacity, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    size_t n = kvformat(buf, capacity, fmt, ap);
    va_end(ap);
    return n;
}

void kvprintf(const char* fmt, va_list ap) {
    UINT64 flags = arch_irq_save();
    format(0, fmt, ap);
    arch_irq_restore(flags);
}

// Variadic front-end wrapper that initializes a va_list and delegates to kvprintf().
void kprintf(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
}
