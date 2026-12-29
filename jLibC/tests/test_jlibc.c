// File: ./jLibC/tests/test_jlibc.c
// ==============================================================================
// jLibC Host-Side Unit Test Suite (ASan + UBSan)
// Target:      Host Linux (compiled WITHOUT -Iinclude and WITHOUT host_prefix.h)
// Description: Exercises ctype, string, alloc, strto, algo, snprintf, and sscanf
//              edge cases against the j_-prefixed object files.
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

int main(void) {
    if (test_ctype() != 0)           return 1;
    if (test_string() != 0)          return 2;
    if (test_alloc() != 0)           return 3;
    if (test_strto_and_algo() != 0)  return 4;
    if (test_printf_scanf() != 0)    return 5;

    int line = test_runtime();
    if (line != 0) {
        fprintf(stderr, "[FAIL] tests/test_runtime.c:%d\n", line);
        return 6;
    }
    printf("[OK] jLibC host unit tests passed under ASan + UBSan\n");
    return 0;
}
