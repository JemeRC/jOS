// File: ./jLibC/src/fnmatch/fnmatch.c
// ==============================================================================
// jLibC Filename Pattern Matching Implementation
// ==============================================================================

#include <fnmatch.h>
#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

enum {
    BRK_UNCLOSED = -1,
    BRK_NOMATCH  =  0,
    BRK_MATCH    =  1
};

static inline unsigned char fnm_fold(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    return c;
}

static inline unsigned char fnm_swap_case(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    if (c >= (unsigned char)'a' && c <= (unsigned char)'z') {
        return (unsigned char)(c - ('a' - 'A'));
    }
    return c;
}

static inline bool chars_equal(unsigned char a, unsigned char b, bool casefold) {
    if (a == b) {
        return true;
    }
    return casefold && (fnm_fold(a) == fnm_fold(b));
}

static inline bool class_name_eq(const char* name, size_t len, const char* lit) {
    size_t lit_len = strlen(lit);
    return len == lit_len && memcmp(name, lit, len) == 0;
}

// Returns 1 if c belongs to the named POSIX class, 0 if not, -1 if unknown.
static int match_posix_class(const char* name,
                             size_t len,
                             unsigned char c,
                             bool casefold) {
    int ic = (int)c;
    if (class_name_eq(name, len, "alnum"))  return isalnum(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "alpha"))  return isalpha(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "blank"))  return (c == ' ' || c == '\t') ? 1 : 0;
    if (class_name_eq(name, len, "cntrl"))  return iscntrl(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "digit"))  return isdigit(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "graph"))  return isgraph(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "lower"))  return (casefold ? isalpha(ic) : islower(ic)) ? 1 : 0;
    if (class_name_eq(name, len, "print"))  return isprint(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "punct"))  return ispunct(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "space"))  return isspace(ic)  ? 1 : 0;
    if (class_name_eq(name, len, "upper"))  return (casefold ? isalpha(ic) : isupper(ic)) ? 1 : 0;
    if (class_name_eq(name, len, "xdigit")) return isxdigit(ic) ? 1 : 0;
    return -1;
}

static bool is_leading_dot(const char* string, const char* s,
                           bool pathname, bool period) {
    return period && *s == '.' && (s == string || (pathname && s[-1] == '/'));
}

static int match_bracket(const char* p,
                         unsigned char c,
                         int flags,
                         const char** out_next) {
    bool noescape = (flags & FNM_NOESCAPE) != 0;
    bool casefold = (flags & FNM_CASEFOLD) != 0;

    if (*p != '[') {
        return BRK_UNCLOSED;
    }
    p++;
    if (*p == '\0') {
        return BRK_UNCLOSED;
    }

    bool negate = false;
    if (*p == '!' || *p == '^') {
        negate = true;
        p++;
    }

    bool matched = false;
    bool first   = true;
    unsigned char alt = casefold ? fnm_swap_case(c) : c;

    while (*p != '\0' && (first || *p != ']')) {
        first = false;

        if (*p == '[' && p[1] == ':') {
            const char* end = strstr(p + 2, ":]");
            if (end != NULL) {
                int cls = match_posix_class(p + 2, (size_t)(end - (p + 2)), c, casefold);
                if (cls < 0) {
                    return BRK_NOMATCH;
                }
                if (cls > 0) {
                    matched = true;
                }
                p = end + 2;
                continue;
            }
        }

        unsigned char lo;
        if (!noescape && *p == '\\') {
            if (p[1] == '\0') {
                return BRK_UNCLOSED;
            }
            lo = (unsigned char)p[1];
            p += 2;
        } else {
            lo = (unsigned char)*p++;
        }

        if (*p == '-' && p[1] != ']' && p[1] != '\0') {
            p++;
            unsigned char hi;
            if (!noescape && *p == '\\') {
                if (p[1] == '\0') {
                    return BRK_UNCLOSED;
                }
                hi = (unsigned char)p[1];
                p += 2;
            } else {
                hi = (unsigned char)*p++;
            }

            if (lo <= hi) {
                if ((c >= lo && c <= hi) || (casefold && alt >= lo && alt <= hi)) {
                    matched = true;
                }
            }
        } else if (chars_equal(lo, c, casefold)) {
            matched = true;
        }
    }

    if (*p != ']') {
        return BRK_UNCLOSED;
    }
    *out_next = p + 1;
    return (matched != negate) ? BRK_MATCH : BRK_NOMATCH;
}

int fnmatch(const char* pattern, const char* string, int flags) {
    if (pattern == NULL || string == NULL) {
        return FNM_NOMATCH;
    }

    const bool noescape = (flags & FNM_NOESCAPE) != 0;
    const bool pathname = (flags & FNM_PATHNAME) != 0;
    const bool period   = (flags & FNM_PERIOD) != 0;
    const bool casefold = (flags & FNM_CASEFOLD) != 0;
    const bool lead_dir = (flags & FNM_LEADING_DIR) != 0;

    const char* p      = pattern;
    const char* s      = string;
    const char* star_p = NULL;
    const char* star_s = NULL;

    while (*s != '\0') {
        if (lead_dir && *p == '\0' && *s == '/') {
            return 0;
        }

        if (*p == '*') {
            if (is_leading_dot(string, s, pathname, period)) {
                return FNM_NOMATCH;
            }
            while (*p == '*') {
                p++;
            }
            star_p = p;
            star_s = s;
            continue;
        }

        if (*p == '?') {
            if ((pathname && *s == '/') ||
                is_leading_dot(string, s, pathname, period)) {
                goto backtrack;
            }
            p++;
            s++;
            continue;
        }

        if (*p == '[') {
            const char* next_p = NULL;
            int bres = match_bracket(p, (unsigned char)*s, flags, &next_p);
            if (bres != BRK_UNCLOSED) {
                if (bres == BRK_MATCH &&
                    !(pathname && *s == '/') &&
                    !is_leading_dot(string, s, pathname, period)) {
                    p = next_p;
                    s++;
                    continue;
                }
                goto backtrack;
            }
            // Unclosed '[' falls through to literal '[' comparison.
        }

        if (*p != '\0') {
            unsigned char pc = (unsigned char)*p;
            size_t plen = 1U;
            if (!noescape && pc == '\\') {
                if (p[1] == '\0') {
                    return FNM_NOMATCH;
                }
                pc = (unsigned char)p[1];
                plen = 2U;
            }
            if (chars_equal(pc, (unsigned char)*s, casefold)) {
                p += plen;
                s++;
                continue;
            }
        }

    backtrack:
        if (star_p != NULL && !(pathname && *star_s == '/')) {
            star_s++;
            p = star_p;
            s = star_s;
            continue;
        }
        return FNM_NOMATCH;
    }

    while (*p == '*') {
        p++;
    }
    return (*p == '\0') ? 0 : FNM_NOMATCH;
}