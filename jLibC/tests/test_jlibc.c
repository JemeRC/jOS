// File: ./jLibC/tests/test_jlibc.c
// ==============================================================================
// jLibC Host-Side Unit Test Suite (ASan + UBSan)
// Target:      Host Linux (compiled WITHOUT -Iinclude and WITHOUT host_prefix.h)
// Description: Exercises ctype, string, alloc, strto, algo, snprintf, sscanf,
//              libgen, inttypes, and getopt edge cases against j_-prefixed objects.
// ==============================================================================

#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// Match jLibC/include/errno.h numeric values explicitly.
#define J_EOVERFLOW 75
#define J_EINVAL    22
#define J_ERANGE    34
#define J_ENOMEM    12
#define J_ENOENT    2
#define J_RAND_MAX  0x7FFFFFFF

typedef struct { int quot; int rem; } j_div_t;
typedef struct { intmax_t quot; intmax_t rem; } j_imaxdiv_t;

// Layout-identical mirror of struct option from jLibC/include/getopt.h.
struct j_option {
    const char* name;
    int         has_arg;
    int*        flag;
    int         val;
};

int* __jlibc_errno_location(void);
#define g_j_errno (*__jlibc_errno_location())
int test_runtime(void);

// Declarations for j_-prefixed jLibC functions under test.
extern int j_isupper(int c);
extern int j_islower(int c);
extern int j_isalnum(int c);
extern int j_toascii(int c);
extern int j_isalpha(int c);
extern int j_isdigit(int c);
extern int j_isxdigit(int c);
extern int j_isspace(int c);
extern int j_isblank(int c);
extern int j_iscntrl(int c);
extern int j_isprint(int c);
extern int j_isgraph(int c);
extern int j_ispunct(int c);
extern int j_tolower(int c);
extern int j_toupper(int c);
extern int j_isascii(int c);

extern void*  j_memcpy(void* d, const void* s, size_t n);
extern void*  j_memmove(void* d, const void* s, size_t n);
extern void*  j_memset(void* d, int c, size_t n);
extern int    j_memcmp(const void* a, const void* b, size_t n);
extern void*  j_memchr(const void* s, int c, size_t n);
extern size_t j_strlen(const char* s);
extern size_t j_strnlen(const char* s, size_t maxlen);
extern char*  j_strcpy(char* d, const char* s);
extern char*  j_strncpy(char* d, const char* s, size_t n);
extern char*  j_strcat(char* d, const char* s);
extern char*  j_strncat(char* d, const char* s, size_t n);
extern int    j_strcmp(const char* a, const char* b);
extern int    j_strncmp(const char* a, const char* b, size_t n);
extern size_t j_strxfrm(char* d, const char* s, size_t n);
extern char*  j_strchr(const char* s, int c);
extern char*  j_strrchr(const char* s, int c);
extern size_t j_strspn(const char* s, const char* accept);
extern size_t j_strcspn(const char* s, const char* reject);
extern char*  j_strpbrk(const char* s, const char* accept);
extern char*  j_strstr(const char* h, const char* n);
extern char*  j_strtok_r(char* s, const char* d, char** save);
extern char*  j_strerror(int errnum);
extern int    j_strerror_r(int errnum, char* buf, size_t buflen);
extern char*  j_strdup(const char* s);
extern char*  j_strndup(const char* s, size_t n);

extern void* j_sbrk(intptr_t increment);
extern void* j_malloc(size_t size);
extern void* j_calloc(size_t nmemb, size_t size);
extern void* j_realloc(void* ptr, size_t size);
extern void* j_aligned_alloc(size_t alignment, size_t size);
extern void  j_free(void* ptr);

extern long               j_strtol(const char* s, char** end, int base);
extern unsigned long      j_strtoul(const char* s, char** end, int base);
extern long long          j_strtoll(const char* s, char** end, int base);
extern unsigned long long j_strtoull(const char* s, char** end, int base);
extern int                j_atoi(const char* s);

extern int     j_abs(int j);
extern j_div_t j_div(int numer, int denom);
extern void*   j_bsearch(const void* key, const void* base, size_t nmemb,
                         size_t size, int (*cmp)(const void*, const void*));
extern void    j_qsort(void* base, size_t nmemb, size_t size,
                       int (*cmp)(const void*, const void*));
extern void    j_srand(unsigned int seed);
extern int     j_rand(void);

extern int j_snprintf(char* str, size_t size, const char* fmt, ...);
extern int j_sscanf(const char* str, const char* fmt, ...);

extern char* j_basename(char* path);
extern char* j_dirname(char* path);

extern intmax_t    j_imaxabs(intmax_t j);
extern j_imaxdiv_t j_imaxdiv(intmax_t numer, intmax_t denom);
extern intmax_t    j_strtoimax(const char* s, char** end, int base);
extern uintmax_t   j_strtoumax(const char* s, char** end, int base);
extern intmax_t    j_wcstoimax(const wchar_t* s, wchar_t** end, int base);
extern uintmax_t   j_wcstoumax(const wchar_t* s, wchar_t** end, int base);

extern char* j_optarg;
extern int   j_optind;
extern int   j_opterr;
extern int   j_optopt;
extern int   j_getopt(int argc, char* const argv[], const char* optstring);
extern int   j_getopt_long(int argc, char* const argv[], const char* optstring,
                           const struct j_option* longopts, int* longindex);
extern int   j_getopt_long_only(int argc, char* const argv[], const char* optstring,
                                const struct j_option* longopts, int* longindex);

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg)); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

static int cmp_int(const void* a, const void* b) {
    int va = *(const int*)a;
    int vb = *(const int*)b;
    return (va > vb) - (va < vb);
}

static int test_ctype(void) {
    // The host starts in the C locale. Compare truth values, not bit masks.
    for (int c = EOF; c <= UCHAR_MAX; c++) {
#define COMPARE_PREDICATE(fn) CHECK(!!j_##fn(c) == !!fn(c), #fn)
        COMPARE_PREDICATE(isalnum);
        COMPARE_PREDICATE(isalpha);
        COMPARE_PREDICATE(isblank);
        COMPARE_PREDICATE(iscntrl);
        COMPARE_PREDICATE(isdigit);
        COMPARE_PREDICATE(isgraph);
        COMPARE_PREDICATE(islower);
        COMPARE_PREDICATE(isprint);
        COMPARE_PREDICATE(ispunct);
        COMPARE_PREDICATE(isspace);
        COMPARE_PREDICATE(isupper);
        COMPARE_PREDICATE(isxdigit);
#undef COMPARE_PREDICATE
        CHECK(j_toupper(c) == toupper(c) && j_tolower(c) == tolower(c), "case conversion");
        CHECK(j_isascii(c) == (c >= 0 && c < 128), "isascii");
        CHECK(j_toascii(c) == (c & 127), "toascii");
    }

    CHECK(j_isalpha('A') && j_isalpha('z') && !j_isalpha('0'), "isalpha");
    CHECK(j_isdigit('5') && !j_isdigit('a'), "isdigit");
    CHECK(j_isxdigit('f') && j_isxdigit('A') && !j_isxdigit('g'), "isxdigit");
    CHECK(j_isspace('\t') && j_isspace('\n') && !j_isspace('x'), "isspace");
    CHECK(j_isblank(' ') && j_isblank('\t') && !j_isblank('\n'), "isblank");
    CHECK(j_iscntrl(0x00) && j_iscntrl(0x7F) && !j_iscntrl(' '), "iscntrl");
    CHECK(j_isprint(' ') && !j_isgraph(' ') && j_isgraph('!'), "print/graph");
    CHECK(j_ispunct('.') && !j_ispunct('A'), "ispunct");
    CHECK(j_tolower('Z') == 'z' && j_toupper('a') == 'A', "case conv");
    CHECK(!j_isalpha(-1) && !j_isspace(0x80) && !j_isascii(0x80), "EOF/non-ASCII");
    return 0;
}

static int test_string(void) {
    char ov[] = "0123456789ABCDEF";
    CHECK(j_memmove(ov + 4, ov, 12) == ov + 4, "memmove ret");
    CHECK(j_memcmp(ov, "01230123456789AB", 16) == 0, "memmove overlap");
    CHECK(j_memmove(ov, ov + 4, 12) == ov, "memmove fwd ret");
    CHECK(j_memcmp(ov, "0123456789AB89AB", 16) == 0, "memmove fwd");

    unsigned char lo = 0x7FU, hi = 0x80U;
    CHECK(j_memcmp(&lo, &hi, 1) < 0, "memcmp unsigned");
    CHECK(j_memchr("ab\0cd", 'c', 5) != NULL, "memchr past NUL");

    char buf[32];
    j_memset(buf, 'X', sizeof(buf));
    j_strncpy(buf, "hi", 6);
    CHECK(buf[2] == '\0' && buf[5] == '\0' && buf[6] == 'X', "strncpy pad");
    j_strncat(buf, "12345", 3);
    CHECK(j_strcmp(buf, "hi123") == 0, "strncat");
    CHECK(j_strnlen("abcdef", 3) == 3U && j_strnlen("ab", 5) == 2U, "strnlen");
    CHECK(j_strcpy(buf, "ab") == buf && j_strcat(buf, "cd") == buf &&
          j_strcmp(buf, "abcd") == 0, "strcpy/strcat");
    CHECK(j_strncmp("abcd", "abxy", 2) == 0 && j_strncmp("abcd", "abxy", 3) < 0,
          "strncmp");
    CHECK(j_strxfrm(NULL, "abc", 0) == 3U, "strxfrm query len");

    CHECK(j_strspn("123ab", "0123456789") == 3U, "strspn");
    CHECK(j_strcspn("ab=1", "=;") == 2U, "strcspn");
    CHECK(j_strpbrk("hello,world", ",!")[0] == ',', "strpbrk");
    CHECK(j_strcmp(j_strstr("aaab", "aab"), "aab") == 0, "strstr backtrack");
    CHECK(j_strchr("abc", '\0')[0] == '\0', "strchr NUL");
    CHECK(j_strrchr("ababa", 'a')[1] == '\0', "strrchr last");

    char  tokbuf[] = "a,,b c";
    char* save     = NULL;
    CHECK(j_strcmp(j_strtok_r(tokbuf, ", ", &save), "a") == 0, "strtok_r 1");
    CHECK(j_strcmp(j_strtok_r(NULL, ", ", &save), "b") == 0, "strtok_r 2");
    CHECK(j_strcmp(j_strtok_r(NULL, ", ", &save), "c") == 0, "strtok_r 3");
    CHECK(j_strtok_r(NULL, ", ", &save) == NULL, "strtok_r end");

    CHECK(j_strlen(j_strerror(J_ENOENT)) > 0U, "strerror known");
    CHECK(j_strcmp(j_strerror(-5), "Unknown error -5") == 0, "strerror neg");
    char ebuf[4];
    CHECK(j_strerror_r(J_ENOENT, ebuf, sizeof(ebuf)) == J_ERANGE && ebuf[3] == '\0',
          "strerror_r ERANGE");
    CHECK(j_strerror_r(999, buf, sizeof(buf)) == J_EINVAL, "strerror_r unknown");

    char* dup = j_strdup("jLibC");
    char* ndp = j_strndup("jLibC-extra", 5);
    CHECK(dup && j_strcmp(dup, "jLibC") == 0, "strdup");
    CHECK(ndp && j_strcmp(ndp, "jLibC") == 0, "strndup");
    j_free(dup);
    j_free(ndp);
    return 0;
}

static int test_alloc(void) {
    CHECK(j_malloc(0) == NULL, "malloc(0)");
    uintptr_t base = (uintptr_t)j_sbrk(0);
    unsigned char* large = j_malloc(131072);
    CHECK(large && (uintptr_t)j_sbrk(0) >= base + 131072, "heap grows beyond 64 KiB");
    large[0] = 17;
    large[131071] = 42;
    unsigned char* grown = j_realloc(large, 2097152);
    CHECK(grown && grown[0] == 17 && grown[131071] == 42, "heap growth retains data");
    uintptr_t peak = (uintptr_t)j_sbrk(0);
    CHECK(!j_realloc(grown, 8388608) && grown[0] == 17 &&
          (uintptr_t)j_sbrk(0) == peak, "failed realloc preserves heap");
    CHECK(j_sbrk(-4096) == (void*)-1, "raw shrink cannot unmap allocator state");
    j_free(grown);
    CHECK((uintptr_t)j_sbrk(0) < peak, "unused pages returned");
    g_j_errno = 0;
    CHECK(j_calloc(SIZE_MAX / 2U + 1U, 2U) == NULL && g_j_errno == J_ENOMEM,
          "calloc overflow");

    unsigned char* a = (unsigned char*)j_malloc(64);
    unsigned char* b = (unsigned char*)j_malloc(64);
    CHECK(a && b && a != b, "malloc distinct");
    j_memset(a, 0x5A, 64);

    // Shrink + grow in place after freeing neighbor.
    a = (unsigned char*)j_realloc(a, 32);
    CHECK(a && a[0] == 0x5A && a[31] == 0x5A, "realloc shrink");
    j_free(b);
    a = (unsigned char*)j_realloc(a, 128);
    CHECK(a && a[0] == 0x5A && a[31] == 0x5A, "realloc grow");
    j_free(a);

    void* al = j_aligned_alloc(256, 512);
    CHECK(al && ((uintptr_t)al % 256U) == 0U, "aligned_alloc 256");
    j_memset(al, 0x33, 512);
    al = j_realloc(al, 1024);
    CHECK(al && ((unsigned char*)al)[511] == 0x33, "realloc aligned");
    j_free(al);

    g_j_errno = 0;
    CHECK(j_aligned_alloc(3, 6) == NULL && g_j_errno == J_EINVAL,
          "aligned_alloc non-pow2");
    return 0;
}

static int test_strto_and_algo(void) {
    char* end = NULL;

    g_j_errno = 0;
    CHECK(j_strtol("0xz", &end, 0) == 0L && j_strcmp(end, "xz") == 0 &&
          g_j_errno == 0, "strtol 0xz");

    g_j_errno = 0;
    CHECK(j_strtol("-9223372036854775808", &end, 10) == LONG_MIN &&
          g_j_errno == 0 && *end == '\0', "strtol LONG_MIN");

    g_j_errno = 0;
    CHECK(j_strtol("999999999999999999999999", &end, 10) == LONG_MAX &&
          g_j_errno == J_ERANGE && *end == '\0', "strtol overflow");

    g_j_errno = 0;
    CHECK(j_strtoll("-9223372036854775808", &end, 10) == LLONG_MIN &&
          g_j_errno == 0 && *end == '\0', "strtoll LLONG_MIN");

    g_j_errno = 0;
    CHECK(j_strtoull("18446744073709551615", &end, 10) == ULLONG_MAX &&
          g_j_errno == 0 && *end == '\0', "strtoull ULLONG_MAX");

    g_j_errno = 0;
    CHECK(j_strtoull("18446744073709551616", &end, 10) == ULLONG_MAX &&
          g_j_errno == J_ERANGE && *end == '\0', "strtoull overflow");

    g_j_errno = 0;
    CHECK(j_strtoul("0xdeadBEEF", &end, 0) == 0xDEADBEEFUL && g_j_errno == 0,
          "strtoul hex");
    CHECK(j_atoi("  -123x") == -123, "atoi");
    CHECK(j_abs(-7) == 7 && j_div(-17, 5).quot == -3 && j_div(-17, 5).rem == -2,
          "abs/div");

    int arr[] = { 9, -2, 4, 4, 0, 11, -5, 1 };
    size_t n  = sizeof(arr) / sizeof(arr[0]);
    j_qsort(arr, n, sizeof(arr[0]), cmp_int);
    for (size_t i = 1; i < n; i++) {
        CHECK(arr[i - 1] <= arr[i], "qsort order");
    }
    int key = 4, miss = 7;
    CHECK(j_bsearch(&key, arr, n, sizeof(arr[0]), cmp_int) != NULL, "bsearch hit");
    CHECK(j_bsearch(&miss, arr, n, sizeof(arr[0]), cmp_int) == NULL, "bsearch miss");

    j_srand(42U);
    for (int i = 0; i < 64; i++) {
        int r = j_rand();
        CHECK(r >= 0 && r <= J_RAND_MAX, "rand range");
    }
    return 0;
}

static int test_printf_scanf(void) {
    char buf[128];

    // Regression tests for %#o precision and zero-padding.
    CHECK(j_snprintf(buf, sizeof(buf), "%#o", 0) == 1 && j_strcmp(buf, "0") == 0,
          "%#o 0");
    CHECK(j_snprintf(buf, sizeof(buf), "%#.0o", 0) == 1 && j_strcmp(buf, "0") == 0,
          "%#.0o 0");
    CHECK(j_snprintf(buf, sizeof(buf), "%#.2o", 5) == 2 && j_strcmp(buf, "05") == 0,
          "%#.2o 5");
    CHECK(j_snprintf(buf, sizeof(buf), "%#04o", 5) == 4 && j_strcmp(buf, "0005") == 0,
          "%#04o 5");
    CHECK(j_snprintf(buf, sizeof(buf), "%#04o", 0) == 4 && j_strcmp(buf, "0000") == 0,
          "%#04o 0");
    CHECK(j_snprintf(buf, sizeof(buf), "%#5.2o", 5) == 5 && j_strcmp(buf, "   05") == 0,
          "%#5.2o 5");
    CHECK(j_snprintf(buf, sizeof(buf), "%#-4.0o", 0) == 4 && j_strcmp(buf, "0   ") == 0,
          "%#-4.0o 0");

    // General formatting & truncation.
    CHECK(j_snprintf(buf, sizeof(buf), "%+06d %#x %.3s %p",
                     -42, 0x2a, "abcdef", (void*)0) == 21 &&
          j_strcmp(buf, "-00042 0x2a abc (nil)") == 0, "mixed printf");
    CHECK(j_snprintf(buf, 4, "abcdef") == 6 && j_strcmp(buf, "abc") == 0,
          "snprintf truncate");
    CHECK(j_snprintf(buf, 4, "%*s", INT_MAX, "x") == INT_MAX &&
          j_strcmp(buf, "   ") == 0, "large truncated width");
    CHECK(j_snprintf(NULL, 0, "%*s", INT_MIN, "") < 0 && g_j_errno == J_EOVERFLOW,
          "negative width overflow");
    CHECK(j_snprintf(NULL, 0, "%2147483648d", 0) < 0, "literal width overflow");
    CHECK(j_snprintf(NULL, 0, "%.*s", -1, "abc") == 3, "negative precision");
    CHECK(j_snprintf(NULL, 0, "abcdef") == 6, "snprintf size=0");

    int  a = 0, b = 0, c = 0;
    char w[16] = { 0 };
    CHECK(j_sscanf("42 -7 0xff hello", "%d %d %i %15s", &a, &b, &c, w) == 4 &&
          a == 42 && b == -7 && c == 255 && j_strcmp(w, "hello") == 0,
          "sscanf basic");
    CHECK(j_sscanf("123", "%[a-z]", w) == 0, "scanset mismatch");
    CHECK(j_sscanf("", "%[a-z]", w) == EOF, "scanset end of input");
    CHECK(j_sscanf("abc123", "%[a-z]%*d", w) == 1 && j_strcmp(w, "abc") == 0,
          "sscanf scanset + suppress");
    return 0;
}

static int test_libgen(void) {
    char empty[] = "";
    CHECK(j_strcmp(j_basename(NULL), ".") == 0, "basename NULL");
    CHECK(j_strcmp(j_basename(empty), ".") == 0, "basename empty");
    CHECK(j_strcmp(j_dirname(NULL), ".") == 0, "dirname NULL");
    CHECK(j_strcmp(j_dirname(empty), ".") == 0, "dirname empty");

    char p1[] = "/";
    char p2[] = "///";
    char p3[] = "usr";
    char p4[] = "usr/";
    char p5[] = "/usr/lib";
    char p6[] = "/usr/lib///";
    char p7[] = "/usr";
    char p8[] = "a/b/c";
    char p9[] = "./foo";
    CHECK(j_strcmp(j_basename(p1), "/") == 0, "basename /");
    CHECK(j_strcmp(j_basename(p2), "/") == 0, "basename ///");
    CHECK(j_strcmp(j_basename(p3), "usr") == 0, "basename usr");
    CHECK(j_strcmp(j_basename(p4), "usr") == 0, "basename usr/");
    CHECK(j_strcmp(j_basename(p5), "lib") == 0, "basename /usr/lib");
    CHECK(j_strcmp(j_basename(p6), "lib") == 0, "basename /usr/lib///");
    CHECK(j_strcmp(j_basename(p7), "usr") == 0, "basename /usr");
    CHECK(j_strcmp(j_basename(p8), "c") == 0, "basename a/b/c");
    CHECK(j_strcmp(j_basename(p9), "foo") == 0, "basename ./foo");

    char d1[] = "/";
    char d2[] = "///";
    char d3[] = "usr";
    char d4[] = "usr/";
    char d5[] = "/usr";
    char d6[] = "///usr";
    char d7[] = "/usr/";
    char d8[] = "/usr/lib";
    char d9[] = "/usr/lib/";
    char d10[] = "/usr///lib";
    char d11[] = "a/b/c";
    char d12[] = "./foo";
    CHECK(j_strcmp(j_dirname(d1), "/") == 0, "dirname /");
    CHECK(j_strcmp(j_dirname(d2), "/") == 0, "dirname ///");
    CHECK(j_strcmp(j_dirname(d3), ".") == 0, "dirname usr");
    CHECK(j_strcmp(j_dirname(d4), ".") == 0, "dirname usr/");
    CHECK(j_strcmp(j_dirname(d5), "/") == 0, "dirname /usr");
    CHECK(j_strcmp(j_dirname(d6), "/") == 0, "dirname ///usr");
    CHECK(j_strcmp(j_dirname(d7), "/") == 0, "dirname /usr/");
    CHECK(j_strcmp(j_dirname(d8), "/usr") == 0, "dirname /usr/lib");
    CHECK(j_strcmp(j_dirname(d9), "/usr") == 0, "dirname /usr/lib/");
    CHECK(j_strcmp(j_dirname(d10), "/usr") == 0, "dirname /usr///lib");
    CHECK(j_strcmp(j_dirname(d11), "a/b") == 0, "dirname a/b/c");
    CHECK(j_strcmp(j_dirname(d12), ".") == 0, "dirname ./foo");
    return 0;
}

static int test_inttypes(void) {
    CHECK(j_imaxabs(INTMAX_C(-42)) == 42, "imaxabs neg");
    CHECK(j_imaxabs(0) == 0 && j_imaxabs(INTMAX_MAX) == INTMAX_MAX, "imaxabs pos");

    j_imaxdiv_t q1 = j_imaxdiv(-17, 5);
    j_imaxdiv_t q2 = j_imaxdiv(17, -5);
    j_imaxdiv_t q3 = j_imaxdiv(-17, -5);
    CHECK(q1.quot == -3 && q1.rem == -2, "imaxdiv -17/5");
    CHECK(q2.quot == -3 && q2.rem == 2, "imaxdiv 17/-5");
    CHECK(q3.quot == 3 && q3.rem == -2, "imaxdiv -17/-5");

    char* end = NULL;
    g_j_errno = 0;
    CHECK(j_strtoimax("  -9223372036854775808", &end, 10) == INTMAX_MIN &&
          g_j_errno == 0 && *end == '\0', "strtoimax INTMAX_MIN");
    g_j_errno = 0;
    CHECK(j_strtoimax("9223372036854775807", &end, 10) == INTMAX_MAX &&
          g_j_errno == 0 && *end == '\0', "strtoimax INTMAX_MAX");
    g_j_errno = 0;
    CHECK(j_strtoimax("9223372036854775808", &end, 10) == INTMAX_MAX &&
          g_j_errno == J_ERANGE, "strtoimax overflow");
    g_j_errno = 0;
    CHECK(j_strtoimax("-9223372036854775809", &end, 10) == INTMAX_MIN &&
          g_j_errno == J_ERANGE, "strtoimax underflow");
    g_j_errno = 0;
    CHECK(j_strtoimax("0x1f", &end, 0) == 31 && g_j_errno == 0 && *end == '\0',
          "strtoimax hex");
    g_j_errno = 0;
    CHECK(j_strtoimax("0xz", &end, 0) == 0 && j_strcmp(end, "xz") == 0 &&
          g_j_errno == 0, "strtoimax 0xz");
    g_j_errno = 0;
    CHECK(j_strtoimax("010", &end, 0) == 8 && g_j_errno == 0, "strtoimax octal");
    g_j_errno = 0;
    CHECK(j_strtoimax("  +zZ", &end, 36) == 1295 && g_j_errno == 0, "strtoimax base36");
    g_j_errno = 0;
    const char* bad = "123";
    CHECK(j_strtoimax(bad, &end, 1) == 0 && g_j_errno == J_EINVAL && end == bad,
          "strtoimax bad base");
    g_j_errno = 0;
    const char* nod = "abc";
    CHECK(j_strtoimax(nod, &end, 10) == 0 && g_j_errno == 0 && end == nod,
          "strtoimax no digits");

    g_j_errno = 0;
    CHECK(j_strtoumax("18446744073709551615", &end, 10) == UINTMAX_MAX &&
          g_j_errno == 0, "strtoumax UINTMAX_MAX");
    g_j_errno = 0;
    CHECK(j_strtoumax("18446744073709551616", &end, 10) == UINTMAX_MAX &&
          g_j_errno == J_ERANGE, "strtoumax overflow");
    g_j_errno = 0;
    CHECK(j_strtoumax("-1", &end, 10) == UINTMAX_MAX && g_j_errno == 0,
          "strtoumax -1 wrap");
    g_j_errno = 0;
    CHECK(j_strtoumax("-18446744073709551616", &end, 10) == UINTMAX_MAX &&
          g_j_errno == J_ERANGE, "strtoumax neg overflow");
    g_j_errno = 0;
    CHECK(j_strtoumax("0Xff", &end, 16) == 255U && g_j_errno == 0, "strtoumax 0Xff");
    g_j_errno = 0;
    CHECK(j_strtoumax("0x", &end, 16) == 0U && j_strcmp(end, "x") == 0 &&
          g_j_errno == 0, "strtoumax 0x");

    wchar_t* wend = NULL;
    g_j_errno = 0;
    CHECK(j_wcstoimax(L" -9223372036854775808", &wend, 10) == INTMAX_MIN &&
          g_j_errno == 0 && *wend == L'\0', "wcstoimax INTMAX_MIN");
    g_j_errno = 0;
    CHECK(j_wcstoimax(L"0xDEADz", &wend, 0) == 0xDEAD && g_j_errno == 0 &&
          *wend == L'z', "wcstoimax hex stop");
    g_j_errno = 0;
    CHECK(j_wcstoimax(L"999999999999999999999999", &wend, 10) == INTMAX_MAX &&
          g_j_errno == J_ERANGE, "wcstoimax overflow");
    g_j_errno = 0;
    CHECK(j_wcstoimax(L"010", &wend, 0) == 8 && g_j_errno == 0, "wcstoimax octal");
    g_j_errno = 0;
    const wchar_t* wide = L"  +x";
    CHECK(j_wcstoimax(wide, &wend, 10) == 0 && wend == wide, "wide no digits");
    CHECK(j_wcstoimax(L"12\u0133", &wend, 10) == 12 && *wend == 0x133,
          "wide non-ASCII must not truncate to a digit");
    g_j_errno = 0;
    CHECK(j_wcstoumax(L"-184467440737095516160!", &wend, 10) == UINTMAX_MAX &&
          g_j_errno == J_ERANGE && *wend == L'!', "wide overflow consumes all digits");
    g_j_errno = 0;
    const wchar_t* wbad = L"123";
    CHECK(j_wcstoimax(wbad, &wend, 37) == 0 && g_j_errno == J_EINVAL &&
          wend == wbad, "wcstoimax bad base");
    g_j_errno = 0;
    CHECK(j_wcstoumax(L"18446744073709551615", &wend, 10) == UINTMAX_MAX &&
          g_j_errno == 0, "wcstoumax UINTMAX_MAX");
    g_j_errno = 0;
    CHECK(j_wcstoumax(L"-2", &wend, 10) == (UINTMAX_MAX - 1U) && g_j_errno == 0,
          "wcstoumax -2 wrap");
    return 0;
}

static int test_getopt(void) {
    j_opterr = 0;

    // Short options: bundled, separate arg, attached arg, stop at non-option.
    char* argv1[] = { "prog", "-ab", "-o", "file", "-cval", "pos1", "-a", NULL };
    j_optind = 0;
    CHECK(j_getopt(7, argv1, "abo:c:") == 'a' && j_optarg == NULL, "getopt -a");
    CHECK(j_getopt(7, argv1, "abo:c:") == 'b' && j_optarg == NULL, "getopt -b");
    CHECK(j_getopt(7, argv1, "abo:c:") == 'o' && j_strcmp(j_optarg, "file") == 0,
          "getopt -o file");
    CHECK(j_getopt(7, argv1, "abo:c:") == 'c' && j_strcmp(j_optarg, "val") == 0,
          "getopt -cval");
    CHECK(j_getopt(7, argv1, "abo:c:") == -1 && j_optind == 5 &&
          j_strcmp(argv1[j_optind], "pos1") == 0, "getopt stop pos1");

    // Optional argument (::) attached vs omitted.
    char* argv2[] = { "prog", "-d123", "-d", "rest", NULL };
    j_optind = 0;
    CHECK(j_getopt(4, argv2, "d::") == 'd' && j_strcmp(j_optarg, "123") == 0,
          "getopt -d123");
    CHECK(j_getopt(4, argv2, "d::") == 'd' && j_optarg == NULL, "getopt -d");
    CHECK(j_getopt(4, argv2, "d::") == -1 && j_optind == 3, "getopt rest");

    // Silent mode (leading ':') and non-silent missing arg.
    char* argv3[] = { "prog", "-x", "-o", NULL };
    j_optind = 0;
    CHECK(j_getopt(3, argv3, ":o:") == '?' && j_optopt == 'x', "getopt unknown");
    CHECK(j_getopt(3, argv3, ":o:") == ':' && j_optopt == 'o', "getopt missing ':'");
    CHECK(j_getopt(3, argv3, ":o:") == -1, "getopt end 3");

    char* argv4[] = { "prog", "-o", NULL };
    j_optind = 0;
    CHECK(j_getopt(2, argv4, "o:") == '?' && j_optopt == 'o', "getopt missing '?'");

    // Return-nonopt mode ('-') and explicit "--" terminator.
    char* argv5[] = { "prog", "pos", "-a", "--", "-b", NULL };
    j_optind = 0;
    CHECK(j_getopt(5, argv5, "-a") == 1 && j_strcmp(j_optarg, "pos") == 0,
          "getopt nonopt");
    CHECK(j_getopt(5, argv5, "-a") == 'a' && j_optarg == NULL, "getopt -a after pos");
    CHECK(j_getopt(5, argv5, "-a") == -1 && j_optind == 4 &&
          j_strcmp(argv5[j_optind], "-b") == 0, "getopt --");

    // Long options: prefix, ambiguous, exact, =arg, next arg, optional, flag, errors.
    static int enabled = 0;
    const struct j_option lopts[] = {
        { "verbose", 0, NULL,     'v' },
        { "output",  1, NULL,     'o' },
        { "color",   2, NULL,     'c' },
        { "alpha",   0, NULL,     'A' },
        { "alpine",  0, NULL,     'P' },
        { "enable",  0, &enabled,  7  },
        { NULL,      0, NULL,      0  }
    };
    int lidx = -1;
    char* argv6[] = {
        "prog", "--verb", "--alp", "--alpha", "--output=out.txt",
        "--output", "next.txt", "--color", "--color=always",
        "--enable", "--verbose=1", "--unknown", "--output", NULL
    };
    j_optind = 0;
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'v' && lidx == 0,
          "long abbrev");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == '?' && j_optopt == 0,
          "long ambiguous");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'A' && lidx == 3,
          "long exact");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'o' &&
          j_strcmp(j_optarg, "out.txt") == 0 && lidx == 1, "long eq arg");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'o' &&
          j_strcmp(j_optarg, "next.txt") == 0 && lidx == 1, "long next arg");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'c' &&
          j_optarg == NULL && lidx == 2, "long opt absent");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 'c' &&
          j_strcmp(j_optarg, "always") == 0 && lidx == 2, "long opt present");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == 0 &&
          enabled == 7 && lidx == 5, "long flag");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == '?' && j_optopt == 'v',
          "long unexpected arg");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == '?' && j_optopt == 0,
          "long unknown");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == ':' && j_optopt == 'o',
          "long missing arg");
    CHECK(j_getopt_long(13, argv6, ":vo:c::", lopts, &lidx) == -1, "long end");

    // getopt_long_only: single-dash long match + fallback to short options.
    char* argv7[] = { "prog", "-verb", "-ab", "-z", NULL };
    j_optind = 0;
    lidx = -1;
    CHECK(j_getopt_long_only(4, argv7, ":ab", lopts, &lidx) == 'v' && lidx == 0,
          "long_only -verb");
    CHECK(j_getopt_long_only(4, argv7, ":ab", lopts, &lidx) == 'a',
          "long_only fallback -a");
    CHECK(j_getopt_long_only(4, argv7, ":ab", lopts, &lidx) == 'b',
          "long_only fallback -b");
    CHECK(j_getopt_long_only(4, argv7, ":ab", lopts, &lidx) == '?' && j_optopt == 'z',
          "long_only unknown -z");
    CHECK(j_getopt_long_only(4, argv7, ":ab", lopts, &lidx) == -1, "long_only end");

    j_opterr = 1;
    return 0;
}

int main(void) {
    if (test_ctype() != 0)           return 1;
    if (test_string() != 0)          return 2;
    if (test_alloc() != 0)           return 3;
    if (test_strto_and_algo() != 0)  return 4;
    if (test_printf_scanf() != 0)    return 5;
    if (test_libgen() != 0)          return 6;
    if (test_inttypes() != 0)        return 7;
    if (test_getopt() != 0)          return 8;

    int line = test_runtime();
    if (line != 0) {
        fprintf(stderr, "[FAIL] tests/test_runtime.c:%d\n", line);
        return 9;
    }
    printf("[OK] jLibC host unit tests passed under ASan + UBSan\n");
    return 0;
}