// File: ./jLibC/tests/test_runtime.c
// Exercise the real jLibC interfaces with a deterministic, in-memory jOS ABI.
// This file is compiled with the public headers and host_prefix.h, like jLibC.
#include <internal/syscalls.h>
#include <alloca.h>
#include <assert.h>
#include <cpio.h>
#include <dirent.h>
#include <elf.h>
#include <endian.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <jos/hard_float.h>
#include <float.h>
#include <getopt.h>
#include <inttypes.h>
#include <iso646.h>
#include <libgen.h>
#include <limits.h>
#include <locale.h>
#include <paths.h>
#include <setjmp.h>
#include <stdalign.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbit.h>
#include <stdbool.h>
#include <stdckdint.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include <strings.h>
#include <sys/cdefs.h>
#include <sys/errno.h>
#include <sys/fcntl.h>
#include <sys/param.h>
#include <sys/queue.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/unistd.h>
#include <sys/utsname.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <spawn.h>
#include <sysexits.h>
#include <tar.h>
#include <unistd.h>
#include <fnmatch.h>
#include <glob.h>
#include <ftw.h>
#include <search.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static SysEnvVar env[SYS_ENV_MAX] = { { "USER", "jos" } };
static const char* cwd = "/";
static char file[64], output[32], err_output[128];
static size_t pos, length, written, err_written, reads;
static int opened, created, spawned, prompt_seen, named, fail_write, capture_stderr;

static const SysDirent dir_entries[] = {
    { .ino = 10, .type = SYS_NODE_FILE, .size = 12, .name = "alpha.txt" },
    { .ino = 11, .type = SYS_NODE_DIR,  .size = 0,  .name = "sub" },
    { .ino = 12, .type = SYS_NODE_DEV,  .size = 0,  .name = "console" },
    { .ino = 13, .type = SYS_NODE_PIPE, .size = 0,  .name = "fifo" },
    { .ino = 14, .type = 99U,           .size = 0,
      .name = "012345678901234567890123456789012345678901234567890123456789012" },
};
#define DIR_ENTRY_COUNT (sizeof(dir_entries) / sizeof(dir_entries[0]))
static size_t dir_pos;
static int dir_opened, dir_fail_read, child_running;

static long metadata(SysStat* st, UINT64 ino, UINT32 type, UINT64 size) {
    *st = (SysStat){ .ino = ino, .type = type, .size = size };
    return SYS_OK;
}

long j_test_syscall(UINT64 nr, UINT64 a, UINT64 b, UINT64 c,
                    UINT64 d, UINT64 e, UINT64 f) {
    (void)d;
    (void)e;
    (void)f;
    const char* path = (const char*)a;
    switch (nr) {
        case SYS_BRK: {
            static _Alignas(4096) unsigned char arena[SYS_HEAP_LIMIT - SYS_HEAP_BASE];
            static size_t used;
            uintptr_t base = (uintptr_t)arena;
            if (a) {
                if (a < base || a - base > sizeof(arena)) return SYS_ERR_NOMEM;
                used = a - base;
            }
            return (long)(base + used);
        }
        case SYS_PIPE:
            if (!a) return SYS_ERR_FAULT;
            ((int*)a)[0] = 8;
            ((int*)a)[1] = 9;
            return SYS_OK;
        case SYS_GETPPID: return 23;
        case SYS_FCNTL:
            if (a == 6 && b == SYS_F_GETFL) return O_RDONLY;
            if (a != 3 || !opened) return SYS_ERR_BADF;
            if (b == SYS_F_DUPFD) return c < 4 ? 4 : (long)c;
            if (b == SYS_F_GETFL) return O_RDWR;
            if (b == SYS_F_SETFL) return SYS_OK;
            return SYS_ERR_INVAL;
        case SYS_DUP2:
            return (a == 3 && opened) ? (long)b : SYS_ERR_BADF;
        case SYS_FTRUNCATE:
            if (a != 3 || !opened) return SYS_ERR_BADF;
            if (b > sizeof(file)) return SYS_ERR_FBIG;
            if (b > length) memset(file + length, 0, b - length);
            length = b;
            return SYS_OK;
        case SYS_ENV_SET:
            if (strcmp(path, "TEST")) return SYS_ERR_INVAL;
            if (b && strlen((const char*)b) >= SYS_ENV_VALUE) return SYS_ERR_NAMETOOLONG;
            strcpy(env[1].name, b ? "TEST" : "");
            strcpy(env[1].value, b ? (const char*)b : "");
            return SYS_OK;
        case SYS_ENV_GET:
            if (a >= SYS_ENV_MAX) return SYS_ERR_INVAL;
            *(SysEnvVar*)b = env[a];
            return SYS_OK;
        case SYS_GETCWD:
            if (b <= strlen(cwd)) return SYS_ERR_NAMETOOLONG;
            strcpy((char*)a, cwd);
            return (long)strlen(cwd);
        case SYS_CHDIR:
            if (strcmp(path, "/dir") || !created) return SYS_ERR_NOENT;
            cwd = "/dir";
            return SYS_OK;
        case SYS_MKDIR:
            if (strcmp(path, "/dir")) return SYS_ERR_INVAL;
            if (created) return SYS_ERR_EXIST;
            created = 1;
            return SYS_OK;
        case SYS_STAT:
            if (!strcmp(path, "/dir") && created)
                return metadata((SysStat*)b, 1, SYS_NODE_DIR, 0);
            if (!strcmp(path, "/dev/console"))
                return metadata((SysStat*)b, 2, SYS_NODE_DEV, 0);
            if (!strcmp(path, "/bin/sh"))
                return metadata((SysStat*)b, 3, SYS_NODE_FILE, 1024);
            if (!strcmp(path, "data"))
                return metadata((SysStat*)b, 4, SYS_NODE_FILE, length);
            return SYS_ERR_NOENT;
        case SYS_FSTAT:
            if (a == 7 && dir_opened) return metadata((SysStat*)b, 1, SYS_NODE_DIR, 0);
            if (a == 8 || a == 9) return metadata((SysStat*)b, 77, SYS_NODE_PIPE, 0);
            if (a == 0) return metadata((SysStat*)b, 5, SYS_NODE_DEV, 0);
            if (a == 1 || a == 6) return metadata((SysStat*)b, 2, SYS_NODE_DEV, 0);
            if (a == 3 && opened) return metadata((SysStat*)b, 4, SYS_NODE_FILE, length);
            return SYS_ERR_BADF;
        case SYS_GETPID: return 41;
        case SYS_UNLINK:
            if (!named || strncmp(path, "/tmp_", 5)) return SYS_ERR_NOENT;
            named = 0;
            return SYS_OK;
        case SYS_OPEN:
            if (!strcmp(path, "/dir")) {
                if (!created) return SYS_ERR_NOENT;
                if (dir_opened) return SYS_ERR_MFILE;
                dir_opened = 1;
                dir_pos = 0;
                return 7;
            }
            if (!strncmp(path, "/tmp_", 5) && (b & O_EXCL)) {
                if (named) return SYS_ERR_EXIST;
                named = 1;
                length = 0;
            } else if (strcmp(path, "data")) {
                return SYS_ERR_NOENT;
            }
            if (opened) return SYS_ERR_MFILE;
            opened = 1;
            pos = 0;
            if (b & O_TRUNC) length = 0;
            return 3;
        case SYS_CLOSE:
            if (a == 7 && dir_opened) {
                dir_opened = 0;
                return SYS_OK;
            }
            if (a != 3 || !opened) return SYS_ERR_BADF;
            opened = 0;
            return SYS_OK;
        case SYS_READDIR:
            if (a != 7 || !dir_opened) return SYS_ERR_BADF;
            if (!b) return SYS_ERR_FAULT;
            if (dir_fail_read) return SYS_ERR_INVAL;
            if (dir_pos >= DIR_ENTRY_COUNT) return 0;
            *(SysDirent*)b = dir_entries[dir_pos++];
            return 1;
        case SYS_WRITE: {
            if (a == 9) return SYS_ERR_PIPE;
            if (a == 2 && capture_stderr) {
                size_t n = c > 2 ? 2 : (size_t)c;
                if (n > sizeof(err_output) - err_written) return SYS_ERR_FBIG;
                memcpy(err_output + err_written, (const void*)b, n);
                err_written += n;
                return (long)n;
            }
            if (a != 1 && (a != 3 || !opened)) return SYS_ERR_BADF;
            if (fail_write && pos >= 2) return SYS_ERR_FBIG;
            // Deliberately return short writes.
            size_t n = c > 2 ? 2 : (size_t)c;
            if (a == 1) {
                if (n > sizeof(output) - written) return SYS_ERR_FBIG;
                memcpy(output + written, (const void*)b, n);
                written += n;
            } else {
                if (n > sizeof(file) - pos) return SYS_ERR_FBIG;
                memcpy(file + pos, (const void*)b, n);
                pos += n;
                if (pos > length) length = pos;
            }
            return (long)n;
        }
        case SYS_READ:
            if (a == 0) {
                prompt_seen = written == 3 && !memcmp(output, "go?", 3);
                return 0;
            }
            if (a != 3 || !opened) return SYS_ERR_BADF;
            reads++;
            if (pos >= length) return 0;
            if (c > length - pos) c = length - pos;
            memcpy((void*)b, file + pos, c);
            pos += c;
            return (long)c;
        case SYS_SEEK: {
            if (a == 7) {
                if (!dir_opened) return SYS_ERR_BADF;
                if (c == SEEK_CUR && b == 0) return (long)dir_pos;
                if (c != SEEK_SET) return SYS_ERR_INVAL;
                long base = 0;
                if ((long)b < -base || (long)b > (long)DIR_ENTRY_COUNT - base)
                    return SYS_ERR_INVAL;
                dir_pos = (size_t)(base + (long)b);
                return (long)dir_pos;
            }
            if (a != 3 || !opened) return SYS_ERR_BADF;
            long base = c == SEEK_CUR ? (long)pos : c == SEEK_END ? (long)length : 0;
            if ((long)b < -base || (long)b > (long)sizeof(file) - base) return SYS_ERR_INVAL;
            pos = (size_t)(base + (long)b);
            return (long)pos;
        }
        case SYS_SPAWN: {
            const char* const* args = (const char* const*)b;
            if (strcmp(path, "/bin/sh") || strcmp(args[0], "sh") ||
                strcmp(args[1], "-c") || strcmp(args[2], "echo hello") || args[3])
                return SYS_ERR_INVAL;
            spawned = 1;
            return 42;
        }
        case SYS_WAIT:
            if (!spawned || (a != 42 && (int)a != -1)) return SYS_ERR_NOENT;
            if (child_running && (c & SYS_WAIT_NOHANG)) return 0;
            spawned = 0;
            if (b) *(int*)b = 7;
            return 42;
        default: return SYS_ERR_NOSYS;
    }
}

static noreturn void test_noreturn_stub(void) {
    for (;;) { }
}

static int check_stdarg_helper(int count, ...) {
    va_list ap, copy;
    int sum_a = 0, sum_b = 0;
    va_start(ap, count);
    va_copy(copy, ap);
    for (int i = 0; i < count; i++) sum_a += va_arg(ap, int);
    for (int i = 0; i < count; i++) sum_b += va_arg(copy, int);
    va_end(copy);
    va_end(ap);
    return (sum_a == sum_b) ? sum_a : -1;
}

static int test_assert_header(void) {
    static_assert(sizeof(intmax_t) >= 8U, "intmax_t must be at least 64 bits");
    static_assert(sizeof(struct dirent) > _JLIBC_DIRENT_NAME_MAX, "dirent layout");

    int hits = 0;
#undef NDEBUG
#include <assert.h>
    assert(++hits == 1);
    CHECK(hits == 1);

#define NDEBUG
#include <assert.h>
    assert(0);
    assert(++hits == 999);
    CHECK(hits == 1);

#undef NDEBUG
#include <assert.h>
    assert(++hits == 2);
    CHECK(hits == 2);
    return 0;
}

static int test_inttypes_macros(void) {
    char buf[64];
    int64_t  s64 = INT64_MIN;
    uint64_t u64 = UINT64_MAX;
    CHECK(snprintf(buf, sizeof(buf), "%" PRId64 " %" PRIx64,
                   s64, (uint64_t)0xCAFEBABEULL) > 0);
    CHECK(!strcmp(buf, "-9223372036854775808 cafebabe"));
    CHECK(snprintf(buf, sizeof(buf), "%" PRIu64 " %" PRIX64,
                   u64, (uint64_t)0xDEADBEEFULL) > 0);
    CHECK(!strcmp(buf, "18446744073709551615 DEADBEEF"));

    int64_t  rs = 0;
    uint64_t ru = 0, rx = 0;
    CHECK(sscanf("-42 18446744073709551615 0xfeed",
                 "%" SCNd64 " %" SCNu64 " %" SCNx64, &rs, &ru, &rx) == 3);
    CHECK(rs == -42 && ru == UINT64_MAX && rx == 0xFEEDU);

    intmax_t  smax = (intmax_t)INT64_C(-123456789012345);
    uintmax_t umax = 0;
    CHECK(snprintf(buf, sizeof(buf), "%" PRIdMAX, smax) > 0);
    CHECK(!strcmp(buf, "-123456789012345"));
    CHECK(sscanf("42", "%" SCNuMAX, &umax) == 1 && umax == 42U);

    uintptr_t pval = (uintptr_t)0x123456789ABCULL;
    uintptr_t rptr = 0;
    CHECK(snprintf(buf, sizeof(buf), "%" PRIxPTR, pval) > 0);
    CHECK(!strcmp(buf, "123456789abc"));
    CHECK(sscanf(buf, "%" SCNxPTR, &rptr) == 1 && rptr == pval);

    int_fast32_t f32 = -77, rf32 = 0;
    CHECK(snprintf(buf, sizeof(buf), "%" PRIdFAST32, f32) > 0 && !strcmp(buf, "-77"));
    CHECK(sscanf(buf, "%" SCNdFAST32, &rf32) == 1 && rf32 == -77);

    uint_least16_t l16 = 54321U, rl16 = 0;
    CHECK(snprintf(buf, sizeof(buf), "%" PRIuLEAST16, l16) > 0 && !strcmp(buf, "54321"));
    CHECK(sscanf(buf, "%" SCNuLEAST16, &rl16) == 1 && rl16 == 54321U);
    return 0;
}

static int test_dirent_runtime(void) {
    CHECK(!opendir(NULL) && errno == EFAULT);
    CHECK(!opendir("") && errno == ENOENT);
    CHECK(!opendir("/missing") && errno == ENOENT);
    CHECK(!opendir("data") && errno == ENOTDIR && !opened);
    CHECK(!fdopendir(-1) && errno == EBADF);
    CHECK(!fdopendir(27) && errno == EBADF);
    CHECK(!fdopendir(6) && errno == ENOTDIR);
    CHECK(closedir(NULL) == -1 && errno == EBADF);
    CHECK(!readdir(NULL) && errno == EBADF);
    CHECK(telldir(NULL) == -1L && errno == EBADF);
    CHECK(dirfd(NULL) == -1 && errno == EBADF);
    rewinddir(NULL);
    seekdir(NULL, 0);

    DIR* dp = opendir("/dir");
    CHECK(dp && dirfd(dp) == 7 && telldir(dp) == 0L);

    const unsigned char want_types[DIR_ENTRY_COUNT] = {
        DT_REG, DT_DIR, DT_CHR, DT_FIFO, DT_UNKNOWN
    };
    for (size_t i = 0; i < DIR_ENTRY_COUNT; i++) {
        struct dirent* ent = readdir(dp);
        CHECK(ent != NULL);
        CHECK(ent->d_ino == (ino_t)dir_entries[i].ino);
        CHECK(ent->d_type == want_types[i]);
        CHECK(ent->d_off == (off_t)(i + 1U));
        CHECK(ent->d_reclen == (unsigned short)sizeof(struct dirent));
        CHECK(!strcmp(ent->d_name, dir_entries[i].name));
        CHECK(telldir(dp) == (long)(i + 1U));
    }

    // End-of-directory must return NULL without altering errno.
    errno = ERANGE;
    CHECK(!readdir(dp) && errno == ERANGE);

    // Invalid and out-of-range seeks must leave position and errno unchanged.
    seekdir(dp, -1L);
    CHECK(telldir(dp) == (long)DIR_ENTRY_COUNT);
    errno = ERANGE;
    seekdir(dp, 999L);
    CHECK(telldir(dp) == (long)DIR_ENTRY_COUNT && errno == ERANGE);

    // Valid seekdir() and rewinddir().
    seekdir(dp, 2L);
    struct dirent* ent = readdir(dp);
    CHECK(ent && ent->d_type == DT_CHR && !strcmp(ent->d_name, "console"));
    CHECK(telldir(dp) == 3L);

    rewinddir(dp);
    CHECK(telldir(dp) == 0L);
    ent = readdir(dp);
    CHECK(ent && ent->d_type == DT_REG && !strcmp(ent->d_name, "alpha.txt"));

    // Propagate kernel readdir error.
    dir_fail_read = 1;
    CHECK(!readdir(dp) && errno == EINVAL);
    dir_fail_read = 0;

    CHECK(closedir(dp) == 0 && !dir_opened);

    // Direct fdopendir() ownership transfer.
    int dfd = open("/dir", O_RDONLY);
    CHECK(dfd == 7 && dir_opened);
    CHECK(lseek(dfd, 1, SEEK_SET) == 1);
    dp = fdopendir(dfd);
    CHECK(dp && dirfd(dp) == 7 && telldir(dp) == 1);
    ent = readdir(dp);
    CHECK(ent && !strcmp(ent->d_name, "sub") && telldir(dp) == 2);
    rewinddir(dp);
    ent = readdir(dp);
    CHECK(ent && !strcmp(ent->d_name, "alpha.txt"));
    CHECK(closedir(dp) == 0 && !dir_opened);
    return 0;
}

static int test_header_smoke(void) {
    char p[] = "/dir/alpha.txt";
    char d[] = "/dir/alpha.txt";
    CHECK(!strcmp(basename(p), "alpha.txt"));
    CHECK(!strcmp(dirname(d), "/dir"));

    const struct option opts[] = {
        { "flag", no_argument,       NULL, 'f' },
        { "name", required_argument, NULL, 'n' },
        { "opt",  optional_argument, NULL, 'o' },
        { NULL,   0,                 NULL,  0  }
    };
    char* argv[] = { "t", "--flag", "--name=ok", NULL };
    optind = 0;
    opterr = 0;
    CHECK(getopt_long(3, argv, "fn:o::", opts, NULL) == 'f');
    CHECK(getopt_long(3, argv, "fn:o::", opts, NULL) == 'n' && !strcmp(optarg, "ok"));
    CHECK(getopt_long(3, argv, "fn:o::", opts, NULL) == -1);
    opterr = 1;
    return 0;
}

static int test_freestanding_headers(void) {
    // stdbool.h
    CHECK(__bool_true_false_are_defined == 1);
    CHECK(sizeof(bool) == 1U);
#if !(true && !false)
#error "stdbool.h true/false failed preprocessor check"
#endif
    bool b_true  = (bool)42;
    bool b_false = (bool)0;
    CHECK(b_true == true && b_false == false);

    // limits.h
    static_assert(CHAR_BIT == 8, "expected 8-bit char");
    CHECK(MB_LEN_MAX == 1 && PIPE_BUF == (int)SYS_PIPE_BUF);
    CHECK(SCHAR_MIN < 0 && SCHAR_MAX > 0 && UCHAR_MAX == 255);
    CHECK(INT_MIN < 0 && INT_MAX > 0 && LONG_MAX > INT_MAX);

    // float.h
    CHECK(FLT_RADIX >= 2 && FLT_ROUNDS == 1);
    CHECK(FLT_EVAL_METHOD >= -1);
    CHECK(FLT_MANT_DIG > 0 && DBL_MANT_DIG >= FLT_MANT_DIG &&
          LDBL_MANT_DIG >= DBL_MANT_DIG);
    CHECK(FLT_DIG >= 6 && DBL_DIG >= 10 && LDBL_DIG >= 10);
    CHECK(FLT_MIN_EXP < 0 && FLT_MAX_EXP > 0);
    CHECK(FLT_MIN_10_EXP < 0 && FLT_MAX_10_EXP > 0);
    CHECK(DBL_MIN_EXP < 0 && DBL_MAX_EXP > 0);
    CHECK(DBL_MIN_10_EXP < 0 && DBL_MAX_10_EXP > 0);
    CHECK(LDBL_MIN_EXP < 0 && LDBL_MAX_EXP > 0);
    CHECK(LDBL_MIN_10_EXP < 0 && LDBL_MAX_10_EXP > 0);
    CHECK(FLT_MAX > 0.0f && DBL_MAX > (double)FLT_MAX &&
          LDBL_MAX >= (long double)DBL_MAX);
    CHECK(FLT_MIN > 0.0f && DBL_MIN > 0.0 && LDBL_MIN > 0.0L);
    CHECK(FLT_EPSILON > 0.0f && (1.0f + FLT_EPSILON) > 1.0f);
    CHECK(DBL_EPSILON > 0.0 && (1.0 + DBL_EPSILON) > 1.0);
    CHECK(LDBL_EPSILON > 0.0L && (1.0L + LDBL_EPSILON) > 1.0L);
#ifdef DECIMAL_DIG
    CHECK(DECIMAL_DIG >= 10);
#endif
#ifdef FLT_TRUE_MIN
    CHECK(FLT_TRUE_MIN > 0.0f && FLT_TRUE_MIN <= FLT_MIN);
#endif
#ifdef DBL_TRUE_MIN
    CHECK(DBL_TRUE_MIN > 0.0 && DBL_TRUE_MIN <= DBL_MIN);
#endif
#ifdef LDBL_TRUE_MIN
    CHECK(LDBL_TRUE_MIN > 0.0L && LDBL_TRUE_MIN <= LDBL_MIN);
#endif

    // iso646.h
    int lhs = 1, rhs = 0, bits = 0x0F;
    CHECK((lhs and lhs) and not (rhs or rhs) and (lhs not_eq 2));
    CHECK((bits bitand 0x03) == 0x03);
    CHECK((bits bitor 0x30) == 0x3F);
    CHECK((bits xor 0xFF) == 0xF0);
    CHECK(((compl 0U) bitand 0xFFU) == 0xFFU);
    bits and_eq 0x06;
    bits or_eq 0x08;
    bits xor_eq 0x02;
    CHECK(bits == 0x0C);

    // stdalign.h
    CHECK(__alignas_is_defined == 1 && __alignof_is_defined == 1);
    alignas(32) unsigned char aligned_buf[32];
    CHECK(((uintptr_t)aligned_buf % 32U) == 0U);
    CHECK(alignof(uint64_t) >= 4U && alignof(uint64_t) <= 8U);
    CHECK(alignof(double) >= 4U && alignof(double) <= 8U);

    // stdnoreturn.h
    void (*volatile nr_fn)(void) = test_noreturn_stub;
    CHECK(nr_fn != NULL);
    return 0;
}

static int test_stdbit_header(void) {
    CHECK(__STDC_VERSION_STDBIT_H__ == 202311L);
    CHECK(__STDC_ENDIAN_NATIVE__ == __STDC_ENDIAN_LITTLE__ ||
          __STDC_ENDIAN_NATIVE__ == __STDC_ENDIAN_BIG__);

    // unsigned char
    unsigned char uc0 = 0U, uc1 = 1U, uc5 = 0x05U, uc8 = 0x08U, uc10 = 0x10U;
    unsigned char uc80 = 0x80U, uc81 = 0x81U, uc_0f = 0x0FU, uc_f0 = 0xF0U;
    unsigned char uc_df = 0xDFU, uc_fb = 0xFBU, uc_ff = 0xFFU;
    CHECK(stdc_leading_zeros(uc0) == 8U && stdc_leading_zeros(uc5) == 5U &&
          stdc_leading_zeros(uc80) == 0U);
    CHECK(stdc_leading_ones(uc0) == 0U && stdc_leading_ones(uc_f0) == 4U &&
          stdc_leading_ones(uc_ff) == 8U);
    CHECK(stdc_trailing_zeros(uc0) == 8U && stdc_trailing_zeros(uc_f0) == 4U &&
          stdc_trailing_zeros(uc5) == 0U);
    CHECK(stdc_trailing_ones(uc0) == 0U && stdc_trailing_ones(uc_0f) == 4U &&
          stdc_trailing_ones(uc_ff) == 8U);
    CHECK(stdc_first_leading_zero(uc_ff) == 0U && stdc_first_leading_zero(uc_df) == 3U);
    CHECK(stdc_first_leading_one(uc0) == 0U && stdc_first_leading_one(uc8) == 5U);
    CHECK(stdc_first_trailing_zero(uc_ff) == 0U && stdc_first_trailing_zero(uc_fb) == 3U);
    CHECK(stdc_first_trailing_one(uc0) == 0U && stdc_first_trailing_one(uc10) == 5U);
    CHECK(stdc_count_ones(uc0) == 0U && stdc_count_ones(uc5) == 2U &&
          stdc_count_ones(uc_ff) == 8U);
    CHECK(stdc_count_zeros(uc0) == 8U && stdc_count_zeros(uc_0f) == 4U &&
          stdc_count_zeros(uc_ff) == 0U);
    CHECK(!stdc_has_single_bit(uc0) && stdc_has_single_bit(uc80) &&
          !stdc_has_single_bit(uc5));
    CHECK(stdc_bit_width(uc0) == 0U && stdc_bit_width(uc5) == 3U &&
          stdc_bit_width(uc80) == 8U);
    CHECK(stdc_bit_floor(uc0) == 0U && stdc_bit_floor(uc5) == 4U &&
          stdc_bit_floor(uc80) == 0x80U);
    CHECK(stdc_bit_ceil(uc0) == 1U && stdc_bit_ceil(uc1) == 1U &&
          stdc_bit_ceil(uc5) == 8U && stdc_bit_ceil(uc81) == 0U);

    // unsigned short
    unsigned short us0 = 0U, us1 = 1U, us_100 = 0x0100U, us_155 = 0x0155U;
    unsigned short us_ovf = 0x8001U, us_max = USHRT_MAX;
    CHECK(stdc_leading_zeros(us0) == 16U && stdc_leading_zeros(us1) == 15U);
    CHECK(stdc_leading_ones(us_max) == 16U && stdc_trailing_ones(us_max) == 16U);
    CHECK(stdc_trailing_zeros(us_100) == 8U && stdc_trailing_zeros(us0) == 16U);
    CHECK(stdc_count_ones(us_max) == 16U && stdc_count_zeros(us_100) == 15U);
    CHECK(stdc_has_single_bit(us_100) && !stdc_has_single_bit(us0));
    CHECK(stdc_bit_width(us_100) == 9U && stdc_bit_floor(us_155) == 0x0100U);
    CHECK(stdc_bit_ceil(us_ovf) == 0U);

    // unsigned int
    unsigned int ui0 = 0U, ui_a5 = 0xA5A5U, ui_msb = 0x80000000U;
    CHECK(stdc_leading_zeros(ui0) == 32U && stdc_leading_zeros(ui_msb) == 0U);
    CHECK(stdc_trailing_zeros(ui_msb) == 31U && stdc_count_ones(ui_a5) == 8U);
    CHECK(stdc_first_leading_one(ui_msb) == 1U && stdc_first_trailing_one(ui_msb) == 32U);
    CHECK(stdc_has_single_bit(ui_msb) && stdc_bit_floor(ui_msb) == ui_msb);
    CHECK(stdc_bit_ceil(ui_msb + 1U) == 0U);

    // unsigned long
    const unsigned int ul_w = (unsigned int)(sizeof(unsigned long) * CHAR_BIT);
    unsigned long ul0 = 0UL, ul_bit = 1UL << 40, ul_max = ULONG_MAX;
    CHECK(stdc_leading_zeros(ul0) == ul_w && stdc_trailing_zeros(ul_bit) == 40U);
    CHECK(stdc_count_ones(ul_max) == ul_w && stdc_first_leading_zero(ul_max) == 0U);
    CHECK(stdc_has_single_bit(ul_bit) && stdc_bit_width(ul_bit) == 41U);
    CHECK(stdc_bit_ceil(ul_bit + 1UL) == (1UL << 41));

    // unsigned long long
    unsigned long long ull0 = 0ULL, ull1 = 1ULL, ull_msb = 1ULL << 63;
    unsigned long long ull_max = ULLONG_MAX;
    CHECK(stdc_leading_zeros(ull0) == 64U && stdc_leading_zeros(ull_msb) == 0U);
    CHECK(stdc_trailing_zeros(ull_msb) == 63U && stdc_count_ones(ull_max) == 64U);
    CHECK(stdc_count_zeros(ull0) == 64U && stdc_first_trailing_zero(ull_max) == 0U);
    CHECK(stdc_has_single_bit(ull_msb) && stdc_bit_floor(ull_msb) == ull_msb);
    CHECK(stdc_bit_ceil(ull1) == 1ULL && stdc_bit_ceil(ull_msb + 1ULL) == 0ULL);
    return 0;
}

static int test_stdckdint_header(void) {
    CHECK(__STDC_VERSION_STDCKDINT_H__ == 202311L);

    int si = 0;
    CHECK(ckd_add(&si, 20, 22) == false && si == 42);
    CHECK(ckd_add(&si, INT_MAX, 1) == true && si == INT_MIN);
    CHECK(ckd_sub(&si, 20, 25) == false && si == -5);
    CHECK(ckd_sub(&si, INT_MIN, 1) == true && si == INT_MAX);
    CHECK(ckd_mul(&si, -6, 7) == false && si == -42);
    CHECK(ckd_mul(&si, INT_MIN, -1) == true && si == INT_MIN);

    uint32_t u32 = 0U;
    CHECK(ckd_add(&u32, UINT32_MAX, 1U) == true && u32 == 0U);
    CHECK(ckd_sub(&u32, 0U, 1U) == true && u32 == UINT32_MAX);
    CHECK(ckd_mul(&u32, 0x10000U, 0x10000U) == true && u32 == 0U);

    int64_t  s64 = 0;
    uint64_t u64 = 0U;
    CHECK(ckd_add(&s64, INT64_MAX, 1) == true && s64 == INT64_MIN);
    CHECK(ckd_mul(&u64, UINT64_MAX, 2ULL) == true && u64 == (UINT64_MAX - 1ULL));
    return 0;
}

static int test_posix_header_only(void) {
    // alloca.h
    volatile size_t dyn_sz = 37U;
    unsigned char* stack_buf = (unsigned char*)alloca(dyn_sz);
    CHECK(stack_buf != NULL);
    memset(stack_buf, 0xA5, dyn_sz);
    CHECK(stack_buf[0] == 0xA5U && stack_buf[36] == 0xA5U);

    // endian.h
    CHECK(LITTLE_ENDIAN == 1234 && BIG_ENDIAN == 4321 && PDP_ENDIAN == 3412);
    CHECK(BYTE_ORDER == LITTLE_ENDIAN || BYTE_ORDER == BIG_ENDIAN);

    uint16_t v16 = 0x1234U;
    uint32_t v32 = 0x12345678U;
    uint64_t v64 = 0x0123456789ABCDEFULL;
    CHECK(be16toh(htobe16(v16)) == v16 && le16toh(htole16(v16)) == v16);
    CHECK(be32toh(htobe32(v32)) == v32 && le32toh(htole32(v32)) == v32);
    CHECK(be64toh(htobe64(v64)) == v64 && le64toh(htole64(v64)) == v64);

    unsigned char b16[2], b32[4], b64[8];
    uint16_t be16 = htobe16(v16), le16 = htole16(v16);
    memcpy(b16, &be16, 2U);
    CHECK(b16[0] == 0x12U && b16[1] == 0x34U);
    memcpy(b16, &le16, 2U);
    CHECK(b16[0] == 0x34U && b16[1] == 0x12U);

    uint32_t be32 = htobe32(v32), le32 = htole32(v32);
    memcpy(b32, &be32, 4U);
    CHECK(b32[0] == 0x12U && b32[1] == 0x34U && b32[2] == 0x56U && b32[3] == 0x78U);
    memcpy(b32, &le32, 4U);
    CHECK(b32[0] == 0x78U && b32[1] == 0x56U && b32[2] == 0x34U && b32[3] == 0x12U);

    uint64_t be64 = htobe64(v64), le64 = htole64(v64);
    memcpy(b64, &be64, 8U);
    CHECK(b64[0] == 0x01U && b64[7] == 0xEFU);
    memcpy(b64, &le64, 8U);
    CHECK(b64[0] == 0xEFU && b64[7] == 0x01U);

    // sys/types.h
    static_assert(sizeof(ssize_t) == 8U && (ssize_t)-1 < 0, "ssize_t");
    static_assert(sizeof(off_t) == 8U && (off_t)-1 < 0, "off_t");
    static_assert(sizeof(ino_t) == 8U && (ino_t)-1 > 0, "ino_t");
    static_assert(sizeof(dev_t) == 8U && sizeof(nlink_t) == 8U, "dev_t/nlink_t");
    static_assert(sizeof(mode_t) == 4U, "mode_t");
    static_assert(sizeof(blksize_t) == 8U && sizeof(blkcnt_t) == 8U, "blk types");
    static_assert(sizeof(fsblkcnt_t) == 8U && sizeof(fsfilcnt_t) == 8U, "fs types");
    static_assert(sizeof(pid_t) == 4U && (pid_t)-1 < 0, "pid_t");
    static_assert(sizeof(id_t) == 4U && sizeof(uid_t) == 4U && sizeof(gid_t) == 4U, "ids");
    static_assert(sizeof(time_t) == 8U && sizeof(clock_t) == 8U, "time/clock");
    static_assert(sizeof(suseconds_t) == 8U && sizeof(useconds_t) == 8U, "useconds");
    static_assert(sizeof(key_t) == 4U && sizeof(caddr_t) == sizeof(char*), "key/caddr");

    // sys/param.h
    CHECK(NBBY == CHAR_BIT && MAXPATHLEN == 256 && MAXHOSTNAMELEN == 64 &&
          DEV_BSIZE == 512);
    CHECK(MIN(3, 7) == 3 && MAX(3, 7) == 7);
    CHECK(howmany(10, 4) == 3 && howmany(8, 4) == 2);
    CHECK(roundup(10, 4) == 12 && roundup(8, 4) == 8);
    CHECK(rounddown(10, 4) == 8 && rounddown(8, 4) == 8);
    CHECK(powerof2(8) && powerof2(1) && !powerof2(6));

    unsigned char bitset[2] = { 0U, 0U };
    CHECK(isclr(bitset, 0) && isclr(bitset, 13));
    setbit(bitset, 13);
    CHECK(isset(bitset, 13) && !isclr(bitset, 13) &&
          bitset[1] == (unsigned char)(1U << 5));
    clrbit(bitset, 13);
    CHECK(isclr(bitset, 13) && !isset(bitset, 13) && bitset[1] == 0U);

    // sys/errno.h, sys/fcntl.h, sys/unistd.h forwarding visibility
    CHECK(EINVAL > 0 && O_RDONLY != 0 && SEEK_SET == 0);
    return 0;
}

static int test_core_freestanding_headers(void) {
    // stddef.h
    struct layout_sample {
        char   a;
        int    b;
        double c;
    };
    static_assert(sizeof(size_t) == sizeof(void*), "size_t width");
    static_assert(sizeof(ptrdiff_t) == sizeof(void*), "ptrdiff_t width");
    static_assert(alignof(max_align_t) >= alignof(long long), "max_align_t ll");
    static_assert(alignof(max_align_t) >= alignof(long double), "max_align_t ld");

    int arr[5] = { 0, 1, 2, 3, 4 };
    ptrdiff_t diff = &arr[4] - &arr[1];
    CHECK(diff == 3 && NULL == (void*)0);
    CHECK(offsetof(struct layout_sample, a) == 0U);
    CHECK(offsetof(struct layout_sample, b) >= sizeof(char));
    CHECK(offsetof(struct layout_sample, c) >= offsetof(struct layout_sample, b) + sizeof(int));
    wchar_t wc = L'J';
    CHECK(wc == L'J');

    // stdarg.h
    CHECK(check_stdarg_helper(4, 10, 20, -5, 17) == 42);
    CHECK(check_stdarg_helper(0) == 0);

    // stdint.h
    static_assert(sizeof(int8_t) == 1U && sizeof(uint8_t) == 1U, "i8");
    static_assert(sizeof(int16_t) == 2U && sizeof(uint16_t) == 2U, "i16");
    static_assert(sizeof(int32_t) == 4U && sizeof(uint32_t) == 4U, "i32");
    static_assert(sizeof(int64_t) == 8U && sizeof(uint64_t) == 8U, "i64");
    static_assert(sizeof(int_least8_t) >= 1U && sizeof(int_least64_t) >= 8U, "least");
    static_assert(sizeof(int_fast8_t) >= 1U && sizeof(int_fast64_t) >= 8U, "fast");
    static_assert(sizeof(intptr_t) == sizeof(void*) && sizeof(uintptr_t) == sizeof(void*), "ptr");
    static_assert(sizeof(intmax_t) >= sizeof(int64_t) && sizeof(uintmax_t) >= sizeof(uint64_t), "max");
    static_assert(SIG_ATOMIC_MIN < SIG_ATOMIC_MAX, "sig_atomic range");
#ifdef WCHAR_MIN
    static_assert(WCHAR_MIN < WCHAR_MAX, "wchar range");
#endif
#ifdef WINT_MIN
    static_assert(WINT_MIN < WINT_MAX, "wint range");
#endif

    CHECK(INT8_MIN == -128 && INT8_MAX == 127 && UINT8_MAX == 255U);
    CHECK(INT16_MIN == -32768 && INT16_MAX == 32767 && UINT16_MAX == 65535U);
    CHECK(INT32_MAX == 2147483647 && UINT32_MAX == 4294967295U);
    CHECK(INT64_MIN == (-INT64_MAX - 1) && UINT64_MAX == 0xFFFFFFFFFFFFFFFFULL);
    CHECK(SIZE_MAX >= UINT64_MAX && PTRDIFF_MIN < 0 && PTRDIFF_MAX > 0);
    CHECK(INTPTR_MIN < 0 && INTPTR_MAX > 0 && UINTPTR_MAX == SIZE_MAX);
    CHECK(INTMAX_MIN < 0 && INTMAX_MAX > 0 && UINTMAX_MAX >= UINT64_MAX);

    CHECK(INT32_C(-7) == -7 && UINT32_C(7) == 7U);
    CHECK(INT64_C(-123456789012345) < 0 &&
          UINT64_C(0x100000000) == 4294967296ULL);
    CHECK(INTMAX_C(-42) == (intmax_t)-42 && UINTMAX_C(42) == (uintmax_t)42U);
    return 0;
}

static int test_stdatomic_header(void) {
    CHECK(ATOMIC_BOOL_LOCK_FREE >= 0 && ATOMIC_INT_LOCK_FREE >= 0 &&
          ATOMIC_POINTER_LOCK_FREE >= 0);

    atomic_int ai = ATOMIC_VAR_INIT(0);
    atomic_init(&ai, 10);
    CHECK(atomic_load(&ai) == 10);
    if (ATOMIC_INT_LOCK_FREE == 2) {
        CHECK(atomic_is_lock_free(&ai));
    }

    atomic_store_explicit(&ai, 20, memory_order_release);
    CHECK(atomic_load_explicit(&ai, memory_order_acquire) == 20);
    CHECK(atomic_exchange(&ai, 30) == 20 && atomic_load(&ai) == 30);

    int expected = 99;
    CHECK(!atomic_compare_exchange_strong(&ai, &expected, 40) && expected == 30);
    CHECK(atomic_compare_exchange_strong(&ai, &expected, 40) && atomic_load(&ai) == 40);

    expected = 40;
    while (!atomic_compare_exchange_weak_explicit(&ai, &expected, 50,
                                                  memory_order_acq_rel,
                                                  memory_order_relaxed)) {
        expected = 40;
    }
    CHECK(atomic_load(&ai) == 50);

    CHECK(atomic_fetch_add(&ai, 5) == 50 && atomic_load(&ai) == 55);
    CHECK(atomic_fetch_sub(&ai, 3) == 55 && atomic_load(&ai) == 52);

    int items[5];
    _Atomic(int*) cursor = ATOMIC_VAR_INIT(items);
    int delta = 2;
    CHECK(atomic_fetch_add(&cursor, delta++) == items && delta == 3);
    CHECK(atomic_fetch_sub(&cursor, 1) == items + 2);
    CHECK(atomic_load(&cursor) == items + 1);

    atomic_uint au = ATOMIC_VAR_INIT(0x0FU);
    CHECK(atomic_fetch_or(&au, 0xF0U) == 0x0FU && atomic_load(&au) == 0xFFU);
    CHECK(atomic_fetch_and(&au, 0x3CU) == 0xFFU && atomic_load(&au) == 0x3CU);
    CHECK(atomic_fetch_xor(&au, 0x0FU) == 0x3CU && atomic_load(&au) == 0x33U);

    CHECK(kill_dependency(atomic_load_explicit(&ai, memory_order_consume)) == 52);
    atomic_thread_fence(memory_order_seq_cst);
    atomic_signal_fence(memory_order_acq_rel);

    atomic_flag flag = ATOMIC_FLAG_INIT;
    CHECK(!atomic_flag_test_and_set(&flag));
    CHECK(atomic_flag_test_and_set_explicit(&flag, memory_order_acquire));
    atomic_flag_clear_explicit(&flag, memory_order_release);
    CHECK(!atomic_flag_test_and_set(&flag));
    atomic_flag_clear(&flag);
    return 0;
}

static int test_cdefs_and_queue_headers(void) {
    // sys/cdefs.h
    typedef int (*cdefs_cb_t)__P((int));
    cdefs_cb_t cb = NULL;
    int __CONCAT(cdefs_, val) = 7;
    int unused_var __unused = 0;
    static const char* s_name = __STRING(jos_cdefs);
    int sample[5] = { 1, 2, 3, 4, 5 };
    struct cdefs_packed_pair {
        uint8_t  a;
        uint32_t b;
    } __packed;
    static_assert(sizeof(struct cdefs_packed_pair) == 5U, "__packed");

    __aligned(16) unsigned char al16[16];
    CHECK(cb == NULL && cdefs_val == 7 && !strcmp(s_name, "jos_cdefs"));
    CHECK(__arraycount(sample) == 5U && ((uintptr_t)al16 % 16U) == 0U);
    CHECK(__predict_true(cdefs_val == 7) && !__predict_false(cdefs_val == 0));
    CHECK(__likely(sample[0] == 1) && !__unlikely(sample[0] == 9));

    // sys/queue.h
    struct q_node {
        int id;
        SLIST_ENTRY(q_node)  sl;
        LIST_ENTRY(q_node)   ll;
        STAILQ_ENTRY(q_node) sq;
        TAILQ_ENTRY(q_node)  tq;
    };
    struct q_node n[4] = {
        { .id = 1 }, { .id = 2 }, { .id = 3 }, { .id = 4 }
    };
    struct q_node* cur;
    struct q_node* tmp;

    // SLIST
    SLIST_HEAD(q_slist, q_node) sl1 = SLIST_HEAD_INITIALIZER(sl1);
    struct q_slist sl2 = SLIST_HEAD_INITIALIZER(sl2);
    SLIST_INIT(&sl1);
    SLIST_INIT(&sl2);
    CHECK(SLIST_EMPTY(&sl1));
    SLIST_INSERT_HEAD(&sl1, &n[0], sl);
    SLIST_INSERT_AFTER(&n[0], &n[2], sl);
    SLIST_INSERT_AFTER(&n[0], &n[1], sl);
    int acc = 0;
    SLIST_FOREACH(cur, &sl1, sl) {
        acc = acc * 10 + cur->id;
    }
    CHECK(acc == 123);
    SLIST_REMOVE(&sl1, &n[1], q_node, sl);
    SLIST_SWAP(&sl1, &sl2, q_node);
    CHECK(SLIST_EMPTY(&sl1) && SLIST_FIRST(&sl2) == &n[0]);
    SLIST_FOREACH_SAFE(cur, &sl2, sl, tmp) {
        if (cur->id == 1) SLIST_REMOVE_HEAD(&sl2, sl);
    }
    CHECK(SLIST_FIRST(&sl2) == &n[2]);
    SLIST_REMOVE_HEAD(&sl2, sl);
    CHECK(SLIST_EMPTY(&sl2));

    // LIST
    LIST_HEAD(q_list, q_node) ll1 = LIST_HEAD_INITIALIZER(ll1);
    struct q_list ll2 = LIST_HEAD_INITIALIZER(ll2);
    LIST_INIT(&ll1);
    LIST_INIT(&ll2);
    LIST_INSERT_HEAD(&ll1, &n[1], ll);
    LIST_INSERT_BEFORE(&n[1], &n[0], ll);
    LIST_INSERT_AFTER(&n[1], &n[2], ll);
    CHECK(LIST_PREV(&n[0], &ll1, q_node, ll) == NULL);
    CHECK(LIST_PREV(&n[1], &ll1, q_node, ll) == &n[0]);
    CHECK(LIST_PREV(&n[2], &ll1, q_node, ll) == &n[1]);
    LIST_REPLACE(&n[1], &n[3], ll);
    acc = 0;
    LIST_FOREACH(cur, &ll1, ll) {
        acc = acc * 10 + cur->id;
    }
    CHECK(acc == 143);
    LIST_REMOVE(&n[3], ll);
    LIST_SWAP(&ll1, &ll2, q_node, ll);
    CHECK(LIST_EMPTY(&ll1) && LIST_FIRST(&ll2) == &n[0]);
    LIST_FOREACH_SAFE(cur, &ll2, ll, tmp) {
        LIST_REMOVE(cur, ll);
    }
    CHECK(LIST_EMPTY(&ll2));

    // STAILQ
    STAILQ_HEAD(q_stailq, q_node) sq1 = STAILQ_HEAD_INITIALIZER(sq1);
    struct q_stailq sq2 = STAILQ_HEAD_INITIALIZER(sq2);
    STAILQ_INIT(&sq1);
    STAILQ_INIT(&sq2);
    STAILQ_INSERT_HEAD(&sq1, &n[1], sq);
    STAILQ_INSERT_TAIL(&sq1, &n[2], sq);
    STAILQ_INSERT_HEAD(&sq1, &n[0], sq);
    CHECK(STAILQ_LAST(&sq1, q_node, sq) == &n[2]);
    STAILQ_INSERT_TAIL(&sq2, &n[3], sq);
    STAILQ_CONCAT(&sq1, &sq2);
    CHECK(STAILQ_EMPTY(&sq2));
    acc = 0;
    STAILQ_FOREACH(cur, &sq1, sq) {
        acc = acc * 10 + cur->id;
    }
    CHECK(acc == 1234);
    STAILQ_REMOVE(&sq1, &n[1], q_node, sq);
    STAILQ_REMOVE_AFTER(&sq1, &n[0], sq);
    STAILQ_SWAP(&sq1, &sq2, q_node);
    CHECK(STAILQ_EMPTY(&sq1));
    acc = 0;
    STAILQ_FOREACH_SAFE(cur, &sq2, sq, tmp) {
        acc = acc * 10 + cur->id;
        STAILQ_REMOVE_HEAD(&sq2, sq);
    }
    CHECK(acc == 14 && STAILQ_EMPTY(&sq2));

    // TAILQ
    TAILQ_HEAD(q_tailq, q_node) tq1 = TAILQ_HEAD_INITIALIZER(tq1);
    struct q_tailq tq2 = TAILQ_HEAD_INITIALIZER(tq2);
    TAILQ_INIT(&tq1);
    TAILQ_INIT(&tq2);
    TAILQ_INSERT_TAIL(&tq1, &n[0], tq);
    TAILQ_INSERT_TAIL(&tq1, &n[2], tq);
    TAILQ_INSERT_AFTER(&tq1, &n[0], &n[1], tq);
    TAILQ_INSERT_BEFORE(&n[0], &n[3], tq);
    CHECK(TAILQ_LAST(&tq1, q_tailq) == &n[2]);
    CHECK(TAILQ_PREV(&n[2], q_tailq, tq) == &n[1]);
    acc = 0;
    TAILQ_FOREACH_REVERSE(cur, &tq1, q_tailq, tq) {
        acc = acc * 10 + cur->id;
    }
    CHECK(acc == 3214);
    TAILQ_REMOVE(&tq1, &n[1], tq);
    TAILQ_REPLACE(&tq1, &n[3], &n[1], tq);
    TAILQ_SWAP(&tq1, &tq2, q_node, tq);
    CHECK(TAILQ_EMPTY(&tq1));
    acc = 0;
    TAILQ_FOREACH_REVERSE_SAFE(cur, &tq2, q_tailq, tq, tmp) {
        acc = acc * 10 + cur->id;
        TAILQ_REMOVE(&tq2, cur, tq);
    }
    CHECK(acc == 312 && TAILQ_EMPTY(&tq2));
    return 0;
}

static int test_elf_and_unix_constants(void) {
    // elf.h
    static_assert(sizeof(Elf32_Ehdr) == 52U && sizeof(Elf64_Ehdr) == 64U, "Ehdr");
    static_assert(sizeof(Elf32_Phdr) == 32U && sizeof(Elf64_Phdr) == 56U, "Phdr");
    static_assert(sizeof(Elf32_Shdr) == 40U && sizeof(Elf64_Shdr) == 64U, "Shdr");
    static_assert(sizeof(Elf32_Sym) == 16U && sizeof(Elf64_Sym) == 24U, "Sym");
    static_assert(sizeof(Elf32_Rel) == 8U && sizeof(Elf64_Rel) == 16U, "Rel");
    static_assert(sizeof(Elf32_Rela) == 12U && sizeof(Elf64_Rela) == 24U, "Rela");
    static_assert(sizeof(Elf32_Dyn) == 8U && sizeof(Elf64_Dyn) == 16U, "Dyn");
    static_assert(sizeof(Elf32_Nhdr) == 12U && sizeof(Elf64_Nhdr) == 12U, "Nhdr");
    static_assert(sizeof(Elf32_auxv_t) == 8U && sizeof(Elf64_auxv_t) == 16U, "auxv");

    CHECK(SELFMAG == 4 && !memcmp(ELFMAG, "\177ELF", SELFMAG));
    CHECK(EM_X86_64 == 62 && EM_AARCH64 == 183 && EM_RISCV == 243);
    CHECK(PT_LOAD == 1U && (PF_R | PF_X) == 5U && SHT_PROGBITS == 1U);
    CHECK(DT_NEEDED == 1 && AT_PAGESZ == 6);

    unsigned char st_info = (unsigned char)ELF64_ST_INFO(STB_GLOBAL, STT_FUNC);
    CHECK(ELF64_ST_BIND(st_info) == STB_GLOBAL && ELF64_ST_TYPE(st_info) == STT_FUNC);
    CHECK(ELF64_ST_VISIBILITY(STV_HIDDEN) == STV_HIDDEN);

    Elf32_Word r32 = ELF32_R_INFO(0x12U, 0x34U);
    Elf64_Xword r64 = ELF64_R_INFO(0x1234UL, 7UL);
    CHECK(ELF32_R_SYM(r32) == 0x12U && ELF32_R_TYPE(r32) == 0x34U);
    CHECK(ELF64_R_SYM(r64) == 0x1234UL && ELF64_R_TYPE(r64) == 7UL);

    // paths.h
    CHECK(!strcmp(_PATH_BSHELL, "/bin/sh") && !strcmp(_PATH_CONSOLE, "/dev/console"));
    CHECK(!strcmp(_PATH_DEVNULL, "/dev/null") && strlen(_PATH_DEFPATH) > 0U);
    CHECK(strlen(_PATH_STDPATH) > 0U && !strcmp(_PATH_TMP, "/tmp/"));

    // sysexits.h
    CHECK(EX_OK == 0 && EX_USAGE == EX__BASE && EX_CONFIG == EX__MAX);
    CHECK(EX_USAGE < EX_DATAERR && EX_NOPERM < EX_CONFIG);

    // tar.h
    CHECK(TMAGLEN == 6 && !memcmp(TMAGIC, "ustar", TMAGLEN));
    CHECK(TVERSLEN == 2 && !memcmp(TVERSION, "00", TVERSLEN));
    CHECK(REGTYPE == '0' && AREGTYPE == '\0' && DIRTYPE == '5' && SYMTYPE == '2');
    CHECK((TUREAD | TUWRITE | TUEXEC) == 00700 && TSUID == 04000);

    // cpio.h
    CHECK(!strcmp(MAGIC, "070707"));
    CHECK((C_IRUSR | C_IWUSR | C_IXUSR) == 00700 && C_ISREG == 0100000 &&
          C_ISDIR == 0040000 && C_ISFIFO == 0010000);
    return 0;
}

static int test_strings_header(void) {
    CHECK(strcasecmp("Hello", "hello") == 0);
    CHECK(strcasecmp("abc", "abd") < 0 && strcasecmp("ABD", "abc") > 0);
    CHECK(strcasecmp("ab", "abc") < 0 && strcasecmp("abc", "ab") > 0);
    CHECK(strncasecmp("HelloWorld", "hELLOx", 5U) == 0);
    CHECK(strncasecmp("abc", "xyz", 0U) == 0);
    CHECK(strncasecmp("abc", "abd", 3U) < 0);
    CHECK(strncasecmp("ab", "ab", 10U) == 0);

    CHECK(ffs(0) == 0 && ffs(1) == 1 && ffs(0x80) == 8 && ffs(INT_MIN) == 32);
    CHECK(ffsl(0L) == 0 && ffsl(1L) == 1 && ffsl((long)(1UL << 40)) == 41);
    CHECK(ffsll(0LL) == 0 && ffsll(1LL) == 1 && ffsll((long long)(1ULL << 63)) == 64);
    return 0;
}

static int test_locale_header(void) {
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C"));
    CHECK(!strcmp(setlocale(LC_NUMERIC, ""), "C"));
    CHECK(!strcmp(setlocale(LC_TIME, "C"), "C"));
    CHECK(!strcmp(setlocale(LC_CTYPE, "POSIX"), "C"));
    CHECK(setlocale(LC_ALL, "ro_RO.UTF-8") == NULL);
    CHECK(setlocale(-1, "C") == NULL);
    CHECK(setlocale(LC_TIME + 1, "C") == NULL);

    struct lconv* lc = localeconv();
    CHECK(lc != NULL);
    CHECK(!strcmp(lc->decimal_point, "."));
    CHECK(!strcmp(lc->thousands_sep, ""));
    CHECK(!strcmp(lc->grouping, ""));
    CHECK(!strcmp(lc->currency_symbol, ""));
    CHECK(lc->frac_digits == CHAR_MAX && lc->int_frac_digits == CHAR_MAX);
    CHECK(lc->p_cs_precedes == CHAR_MAX && lc->n_sign_posn == CHAR_MAX);
    return 0;
}

static int test_utsname_header(void) {
    CHECK(uname(NULL) == -1 && errno == EFAULT);
    struct utsname u;
    CHECK(uname(&u) == 0);
    CHECK(!strcmp(u.sysname, "jOS"));
    CHECK(!strcmp(u.nodename, "jos"));
    CHECK(!strcmp(u.release, "0.1"));
    CHECK(!strcmp(u.version, "jOS-LP64"));
#if defined(__x86_64__)
    CHECK(!strcmp(u.machine, "x86_64"));
#elif defined(__aarch64__)
    CHECK(!strcmp(u.machine, "aarch64"));
#elif defined(__riscv) && (__riscv_xlen == 64)
    CHECK(!strcmp(u.machine, "riscv64"));
#else
    CHECK(!strcmp(u.machine, "unknown"));
#endif
    return 0;
}

static int test_err_header(void) {
    void (*volatile p_err)(int, const char*, ...) = err;
    void (*volatile p_verr)(int, const char*, va_list) = verr;
    void (*volatile p_errx)(int, const char*, ...) = errx;
    void (*volatile p_verrx)(int, const char*, va_list) = verrx;
    CHECK(p_err && p_verr && p_errx && p_verrx);

    // A failed diagnostic must preserve the error being reported.
    errno = EINVAL;
    warnx("closed");
    CHECK(errno == EINVAL);
    clearerr(stderr);
    capture_stderr = 1;

    err_written = 0;
    memset(err_output, 0, sizeof(err_output));
    warnx("note %d", 7);
    fflush(stderr);
    CHECK(err_written == 7U && !strcmp(err_output, "note 7\n"));

    const char* emsg = strerror(EINVAL);
    size_t elen = strlen(emsg);
    err_written = 0;
    memset(err_output, 0, sizeof(err_output));
    errno = EINVAL;
    warn("oops %d", 42);
    fflush(stderr);
    CHECK(err_written == 9U + elen + 1U);
    CHECK(!memcmp(err_output, "oops 42: ", 9U));
    CHECK(!memcmp(err_output + 9U, emsg, elen));
    CHECK(err_output[9U + elen] == '\n');

    const char* null_fmt = NULL;
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wformat-security"
        err_written = 0;
        memset(err_output, 0, sizeof(err_output));
        errno = EINVAL;
        warn(null_fmt);
        fflush(stderr);
        CHECK(err_written == elen + 1U && !memcmp(err_output, emsg, elen) &&
              err_output[elen] == '\n');

        err_written = 0;
        memset(err_output, 0, sizeof(err_output));
        warnx(null_fmt);
        fflush(stderr);
        CHECK(err_written == 1U && err_output[0] == '\n');
    #pragma GCC diagnostic pop
    
    capture_stderr = 0;
    return 0;
}

static jmp_buf sj_env;

__attribute__((noinline))
static void sj_inner(int val) {
    longjmp(sj_env, val);
}

__attribute__((noinline))
static void sj_middle(int val) {
    sj_inner(val);
}

static int test_setjmp_header(void) {
    volatile int stage = 0;
    int kept_a = 13579;
    int kept_b = -24680;

    int rc = setjmp(sj_env);
    if (stage == 0) {
        CHECK(rc == 0);
        stage = 1;
        sj_middle(42);
    } else if (stage == 1) {
        CHECK(rc == 42 && kept_a == 13579 && kept_b == -24680);
        stage = 2;
        sj_inner(0);
    } else if (stage == 2) {
        CHECK(rc == 1 && kept_a == 13579 && kept_b == -24680);
        stage = 3;
        sj_middle(-7);
    } else {
        CHECK(rc == -7 && kept_a == 13579 && kept_b == -24680);
        return 0;
    }
    return __LINE__;
}

static int test_fenv_header(void) {
    CHECK(fesetenv(FE_DFL_ENV) == 0);
    CHECK(fegetround() == FE_TONEAREST);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == 0);

    // Execute both hardware precisions. Verify signed zero, subnormal inputs,
    // NaN and hardware flags separately from the future libm errno policy.
    CHECK(FLT_ROUNDS == 1 && jos_sqrtf_hw(2.25f) == 1.5f);
    CHECK(jos_sqrt_hw(6.25) == 2.5);
    CHECK(__builtin_signbit(jos_sqrt_hw(-0.0)));
    CHECK(jos_sqrt_hw(DBL_TRUE_MIN) == 0x1p-537);
    CHECK(__builtin_isinf(jos_sqrtf_hw(__builtin_inff())));
    CHECK(__builtin_isnan(jos_sqrt_hw(-1.0)));
    CHECK(fetestexcept(FE_INVALID) == FE_INVALID);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(fesetround(FE_DOWNWARD) == 0 && FLT_ROUNDS == 3);
    double lo = jos_sqrt_hw(2.0);
    float lof = jos_sqrtf_hw(2.0f);
    CHECK(fesetround(FE_UPWARD) == 0 && FLT_ROUNDS == 2);
    CHECK(jos_sqrt_hw(2.0) > lo && jos_sqrtf_hw(2.0f) > lof);
    CHECK(fetestexcept(FE_INEXACT) == FE_INEXACT);
    CHECK(fesetround(FE_TOWARDZERO) == 0 && FLT_ROUNDS == 0);
    CHECK(fesetenv(FE_DFL_ENV) == 0);

    // Individual raise/clear/test.
    CHECK(feraiseexcept(FE_DIVBYZERO) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == FE_DIVBYZERO);
    CHECK(feraiseexcept(FE_OVERFLOW | FE_INEXACT) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == (FE_DIVBYZERO | FE_OVERFLOW | FE_INEXACT));
    CHECK(feclearexcept(FE_OVERFLOW) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == (FE_DIVBYZERO | FE_INEXACT));

    // Save/restore subset of flags.
    fexcept_t saved = 0U;
    CHECK(fegetexceptflag(&saved, FE_ALL_EXCEPT) == 0);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(fesetexceptflag(&saved, FE_INEXACT) == 0);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == FE_INEXACT);
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);

    // Rounding modes & invalid mode rejection.
    CHECK(fesetround(FE_DOWNWARD) == 0 && fegetround() == FE_DOWNWARD);
    CHECK(fesetround(FE_UPWARD) == 0 && fegetround() == FE_UPWARD);
    CHECK(fesetround(FE_TOWARDZERO) == 0 && fegetround() == FE_TOWARDZERO);
    CHECK(fesetround(0x12345) != 0 && fegetround() == FE_TOWARDZERO);

    // Real hardware rounding behavior (volatile prevents constant folding).
    volatile double one = 1.0, neg_one = -1.0, tiny = 1e-30;
    CHECK(fesetround(FE_UPWARD) == 0);
    volatile double r_up = one + tiny;
    CHECK(r_up > 1.0);

    CHECK(fesetround(FE_DOWNWARD) == 0);
    volatile double r_dn = neg_one - tiny;
    CHECK(r_dn < -1.0);

    CHECK(fesetround(FE_TOWARDZERO) == 0);
    volatile double r_tz = one + tiny;
    CHECK(r_tz == 1.0);

    // Real hardware divide-by-zero flag.
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    volatile double zero = 0.0;
    volatile double inf = one / zero;
    (void)inf;
    CHECK(fetestexcept(FE_DIVBYZERO) == FE_DIVBYZERO);

    // fegetenv / fesetenv / feholdexcept / feupdateenv.
    fenv_t fp_env;
    CHECK(feclearexcept(FE_ALL_EXCEPT) == 0);
    CHECK(feraiseexcept(FE_OVERFLOW) == 0);
    CHECK(fesetround(FE_UPWARD) == 0);
    CHECK(fegetenv(&fp_env) == 0);

    CHECK(fesetenv(FE_DFL_ENV) == 0);
    CHECK(fegetround() == FE_TONEAREST && fetestexcept(FE_ALL_EXCEPT) == 0);

    CHECK(fesetenv(&fp_env) == 0);
    CHECK(fegetround() == FE_UPWARD && fetestexcept(FE_OVERFLOW) == FE_OVERFLOW);

    CHECK(feholdexcept(&fp_env) == 0);
    CHECK(fegetround() == FE_UPWARD && fetestexcept(FE_ALL_EXCEPT) == 0);
    CHECK(feraiseexcept(FE_INEXACT) == 0);
    CHECK(feupdateenv(&fp_env) == 0);
    CHECK(fegetround() == FE_UPWARD);
    CHECK(fetestexcept(FE_ALL_EXCEPT) == (FE_OVERFLOW | FE_INEXACT));

    CHECK(fesetenv(FE_DFL_ENV) == 0);
    return 0;
}

static int test_wait_header(void) {
    // Status encoding / decoding macros.
    int s_exit = W_EXITCODE(7, 0);
    CHECK(WIFEXITED(s_exit) && WEXITSTATUS(s_exit) == 7);
    CHECK(!WIFSIGNALED(s_exit) && !WIFSTOPPED(s_exit) && !WIFCONTINUED(s_exit));

    int s_sig = 9;
    CHECK(WIFSIGNALED(s_sig) && WTERMSIG(s_sig) == 9 && !WCOREDUMP(s_sig));
    CHECK(!WIFEXITED(s_sig) && !WIFSTOPPED(s_sig) && !WIFCONTINUED(s_sig));

    int s_core = 0x8B;
    CHECK(WIFSIGNALED(s_core) && WTERMSIG(s_core) == 11 && WCOREDUMP(s_core));

    int s_stop = W_STOPCODE(19);
    CHECK(WIFSTOPPED(s_stop) && WSTOPSIG(s_stop) == 19);
    CHECK(!WIFEXITED(s_stop) && !WIFSIGNALED(s_stop) && !WIFCONTINUED(s_stop));

    CHECK(WIFCONTINUED(0xFFFF) && !WIFEXITED(0xFFFF) && !WIFSIGNALED(0xFFFF));

    // Option and PID guards.
    int st = 0x55AA;
    CHECK(waitpid(42, &st, 0x100) == -1 && errno == EINVAL && st == 0x55AA);
    CHECK(waitpid(42, &st, WUNTRACED) == -1 && errno == ENOSYS && st == 0x55AA);
    spawned = child_running = 1;
    CHECK(waitpid(42, &st, WNOHANG) == 0 && st == 0x55AA);
    CHECK(waitpid(-1, &st, WNOHANG) == 0 && st == 0x55AA);
    child_running = 0;
    CHECK(wait(&st) == 42 && WEXITSTATUS(st) == 7);
    CHECK(waitpid(42, NULL, WNOHANG) == -1 && errno == ECHILD);
    st = 0x55AA;
    CHECK(waitpid(0, &st, 0) == -1 && errno == ENOSYS && st == 0x55AA);

    spawned = 1;
    CHECK(waitpid(42, &st, WNOHANG) == 42 && WIFEXITED(st) && WEXITSTATUS(st) == 7);
    spawned = 1;
    CHECK(waitpid(42, NULL, 0) == 42);

    // Missing child must map to ECHILD without touching *wstatus.
    st = 0x1234;
    CHECK(waitpid(999, &st, 0) == -1 && errno == ECHILD && st == 0x1234);
    CHECK(wait(&st) == -1 && errno == ECHILD && st == 0x1234);
    return 0;
}

static int test_spawn_header(void) {
    char arg0[] = "sh";
    char arg1[] = "-c";
    char arg2[] = "echo hello";
    char* args[] = { arg0, arg1, arg2, NULL };
    pid_t child = -1;

    // Attributes API & unsupported flag rejection.
    posix_spawnattr_t attr;
    short flags = 0;
    pid_t pg = 0;
    CHECK(posix_spawnattr_init(NULL) == EINVAL);
    CHECK(posix_spawnattr_init(&attr) == 0);
    CHECK(posix_spawnattr_getflags(&attr, &flags) == 0 && flags == 0);
    CHECK(posix_spawnattr_setflags(&attr, (short)0x1000) == EINVAL);
    CHECK(posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP) == 0);
    CHECK(posix_spawnattr_getflags(&attr, &flags) == 0 &&
          flags == POSIX_SPAWN_SETPGROUP);
    CHECK(posix_spawnattr_setpgroup(&attr, 77) == 0);
    CHECK(posix_spawnattr_getpgroup(&attr, &pg) == 0 && pg == 77);
    CHECK(posix_spawn(&child, "/bin/sh", NULL, &attr, args, NULL) == ENOSYS);
    CHECK(posix_spawnattr_destroy(&attr) == 0);

    // File actions API & leak-free destroy.
    posix_spawn_file_actions_t fa;
    CHECK(posix_spawn_file_actions_init(NULL) == EINVAL);
    CHECK(posix_spawn_file_actions_init(&fa) == 0);
    CHECK(posix_spawn_file_actions_addopen(&fa, -1, "data", O_RDONLY, 0) == EBADF);
    CHECK(posix_spawn_file_actions_addclose(&fa, -1) == EBADF);
    CHECK(posix_spawn_file_actions_adddup2(&fa, 3, -1) == EBADF);

    // Empty file_actions succeeds.
    spawned = 0;
    CHECK(posix_spawn(&child, "/bin/sh", &fa, NULL, args, NULL) == 0);
    CHECK(child == 42 && spawned == 1);

    // Non-empty file_actions must report ENOSYS instead of being ignored.
    CHECK(posix_spawn_file_actions_addopen(&fa, 1, "data", O_WRONLY, 0644) == 0);
    CHECK(posix_spawn_file_actions_adddup2(&fa, 1, 2) == 0);
    CHECK(posix_spawn_file_actions_addclose(&fa, 1) == 0);
    CHECK(posix_spawn(&child, "/bin/sh", &fa, NULL, args, NULL) == ENOSYS);
    CHECK(posix_spawn_file_actions_destroy(&fa) == 0);

    // Parameter validation.
    CHECK(posix_spawn(&child, NULL, NULL, NULL, args, NULL) == EINVAL);
    CHECK(posix_spawn(&child, "", NULL, NULL, args, NULL) == ENOENT);
    CHECK(posix_spawn(&child, "/bin/sh", NULL, NULL, NULL, NULL) == EINVAL);

    char* custom_env[] = { "A=B", NULL };
    spawned = 0;
    CHECK(posix_spawn(&child, "/bin/sh", NULL, NULL, args, custom_env) == ENOSYS);
    CHECK(posix_spawnp(&child, "sh", NULL, NULL, args, custom_env) == ENOSYS);
    CHECK(!spawned);
    strcpy(env[2].name, "PATH");
    env[2].value[0] = 0;
    CHECK(posix_spawnp(&child, "sh", NULL, NULL, args, NULL) == ENOENT && !spawned);
    env[2].name[0] = 0;

    // posix_spawnp() with explicit path and PATH fallback.
    spawned = 0;
    child = -1;
    CHECK(posix_spawnp(&child, "/bin/sh", NULL, NULL, args, NULL) == 0);
    CHECK(child == 42 && spawned == 1);

    if (strstr(_PATH_DEFPATH, "/bin") != NULL) {
        spawned = 0;
        child = -1;
        CHECK(posix_spawnp(&child, "sh", NULL, NULL, args, NULL) == 0);
        CHECK(child == 42 && spawned == 1);
    }
    CHECK(posix_spawnp(&child, "no_such_bin", NULL, NULL, args, NULL) == ENOENT);
    return 0;
}

static int test_uio_header(void) {
    char p1[] = "ab";
    char p2[] = "cd";
    char p3[] = "efg";
    struct iovec w_pair[2] = { { p1, 1U }, { p1 + 1, 1U } };
    struct iovec w_short[2] = { { p2, 2U }, { p3, 3U } };
    struct iovec bad_null[1] = { { NULL, 4U } };
    struct iovec bad_ovf[2] = { { p1, (size_t)INT64_MAX }, { p2, 1U } };

    // Validation errors.
    CHECK(readv(3, w_pair, -1) == -1 && errno == EINVAL);
    CHECK(writev(3, w_pair, UIO_MAXIOV + 1) == -1 && errno == EINVAL);
    CHECK(readv(3, NULL, 1) == -1 && errno == EFAULT);
    CHECK(writev(3, bad_null, 1) == -1 && errno == EFAULT);
    CHECK(writev(3, bad_ovf, 2) == -1 && errno == EINVAL);
    CHECK(readv(3, NULL, 0) == 0);
    CHECK(writev(3, w_pair, 0) == 0);

    // Real writev() / readv() against mock "data" (short-write cap = 2 bytes).
    int fd = open("data", O_RDWR | O_CREAT | O_TRUNC);
    CHECK(fd == 3 && opened);
    CHECK(writev(fd, w_pair, 2) == 2);
    CHECK(writev(fd, w_short, 2) == 2);
    CHECK(lseek(fd, 0, SEEK_SET) == 0);

    char r1[1] = { 0 };
    char r2[3] = { 0 };
    struct iovec r_vec[3] = { { r1, 1U }, { NULL, 0U }, { r2, 3U } };
    CHECK(readv(fd, r_vec, 3) == 4);
    CHECK(r1[0] == 'a' && !memcmp(r2, "bcd", 3U));

    // Propagate descriptor errors.
    CHECK(readv(27, r_vec, 1) == -1 && errno == EBADF);
    CHECK(writev(9, w_pair, 1) == -1 && errno == EPIPE);
    CHECK(close(fd) == 0 && !opened);
    return 0;
}

static int test_fnmatch_header(void) {
    // NULL guards and basic wildcards.
    CHECK(fnmatch(NULL, "a", 0) == FNM_NOMATCH);
    CHECK(fnmatch("a", NULL, 0) == FNM_NOMATCH);
    CHECK(fnmatch("*", "", 0) == 0);
    CHECK(fnmatch("*.txt", "alpha.txt", 0) == 0);
    CHECK(fnmatch("*.txt", "alpha.c", 0) == FNM_NOMATCH);
    CHECK(fnmatch("a?c", "abc", 0) == 0 && fnmatch("a?c", "ac", 0) == FNM_NOMATCH);
    CHECK(fnmatch("a*b*c", "axxxbyyyc", 0) == 0);
    CHECK(fnmatch("a*b*c", "axxxbyyy", 0) == FNM_NOMATCH);

    // Escaping vs FNM_NOESCAPE.
    CHECK(fnmatch("a\\*b", "a*b", 0) == 0);
    CHECK(fnmatch("a\\*b", "axb", 0) == FNM_NOMATCH);
    CHECK(fnmatch("a\\*b", "a\\xb", FNM_NOESCAPE) == 0);
    CHECK(fnmatch("a\\", "a", 0) == FNM_NOMATCH);
    CHECK(fnmatch("a\\", "a\\", FNM_NOESCAPE) == 0);

    // FNM_PATHNAME and FNM_PERIOD.
    CHECK(fnmatch("a*b", "a/b", 0) == 0);
    CHECK(fnmatch("a*b", "a/b", FNM_PATHNAME) == FNM_NOMATCH);
    CHECK(fnmatch("a?b", "a/b", FNM_PATHNAME) == FNM_NOMATCH);
    CHECK(fnmatch("a[/]b", "a/b", FNM_PATHNAME) == FNM_NOMATCH);
    CHECK(fnmatch("*", ".hidden", FNM_PERIOD) == FNM_NOMATCH);
    CHECK(fnmatch(".*", ".hidden", FNM_PERIOD) == 0);
    CHECK(fnmatch("[.]*", ".hidden", FNM_PERIOD) == FNM_NOMATCH);
    CHECK(fnmatch("a/*", "a/.b", FNM_PATHNAME | FNM_PERIOD) == FNM_NOMATCH);
    CHECK(fnmatch("a/*", "a/.b", FNM_PERIOD) == 0);
    CHECK(fnmatch("a/.*", "a/.b", FNM_PATHNAME | FNM_PERIOD) == 0);

    // Bracket expressions, ranges, negation, leading ']', unclosed '[', classes.
    CHECK(fnmatch("[abc]", "b", 0) == 0 && fnmatch("[abc]", "d", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[a-z]", "m", 0) == 0 && fnmatch("[a-z]", "M", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[!a-z]", "5", 0) == 0 && fnmatch("[!a-z]", "m", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[^0-9]", "x", 0) == 0 && fnmatch("[^0-9]", "3", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[]a]", "]", 0) == 0 && fnmatch("[]a]", "a", 0) == 0);
    CHECK(fnmatch("[a-", "[a-", 0) == 0 && fnmatch("[a-", "a", 0) == FNM_NOMATCH);
    CHECK(fnmatch("[[:digit:]][[:alpha:]]", "7Z", 0) == 0);
    CHECK(fnmatch("[[:blank:]]", "\t", 0) == 0);
    CHECK(fnmatch("[[:xdigit:]]", "f", 0) == 0);
    CHECK(fnmatch("[[:lower:]]", "A", FNM_CASEFOLD) == 0);
    CHECK(fnmatch("[[:bogus:]]", "a", 0) == FNM_NOMATCH);

    // FNM_CASEFOLD and FNM_LEADING_DIR.
    CHECK(fnmatch("[A-F]", "c", FNM_CASEFOLD) == 0);
    CHECK(fnmatch("[a-Z]", "a", FNM_CASEFOLD) == FNM_NOMATCH);
    CHECK(fnmatch("foo*", "FOObar", FNM_CASEFOLD) == 0);
    CHECK(fnmatch("foo", "foo/bar/baz", FNM_LEADING_DIR) == 0);
    CHECK(fnmatch("foo*", "foo/bar", FNM_PATHNAME | FNM_LEADING_DIR) == 0);
    CHECK(fnmatch("foo/", "foo/bar", FNM_LEADING_DIR) == FNM_NOMATCH);
    return 0;
}

static char g_glob_err_path[SYS_PATH_MAX];
static int g_glob_err_no = 0;

static int test_glob_errcb(const char* epath, int eerrno) {
    snprintf(g_glob_err_path, sizeof(g_glob_err_path), "%s", epath);
    g_glob_err_no = eerrno;
    return 0;
}

static int test_glob_header(void) {
    glob_t g;

    // Running out of descriptors is a resource failure, not "no match".
    DIR* held = opendir("/dir");
    CHECK(held && glob("/dir/*", 0, NULL, &g) == GLOB_ABORTED);
    CHECK(closedir(held) == 0);
    // Basic wildcard + sorting + GLOB_MARK against mock /dir.
    CHECK(glob("/dir/*", GLOB_MARK, NULL, &g) == 0);
    CHECK(g.gl_pathc == 5U && g.gl_pathv != NULL && g.gl_pathv[5] == NULL);
    CHECK(!strcmp(g.gl_pathv[0],
                  "/dir/012345678901234567890123456789012345678901234567890123456789012"));
    CHECK(!strcmp(g.gl_pathv[1], "/dir/alpha.txt"));
    CHECK(!strcmp(g.gl_pathv[2], "/dir/console"));
    CHECK(!strcmp(g.gl_pathv[3], "/dir/fifo"));
    CHECK(!strcmp(g.gl_pathv[4], "/dir/sub/"));
    globfree(&g);
    CHECK(g.gl_pathc == 0U && g.gl_pathv == NULL);

    // GLOB_NOSORT preserves directory read order.
    CHECK(glob("/dir/*", GLOB_NOSORT, NULL, &g) == 0);
    CHECK(g.gl_pathc == 5U);
    CHECK(!strcmp(g.gl_pathv[0], "/dir/alpha.txt"));
    CHECK(!strcmp(g.gl_pathv[1], "/dir/sub"));
    globfree(&g);

    // Trailing slash matches directories only.
    CHECK(glob("/dir/*/", 0, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], "/dir/sub/"));
    globfree(&g);

    // Literal directory and file matches.
    CHECK(glob("/dir", GLOB_MARK, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], "/dir/"));
    globfree(&g);
    CHECK(glob("/dir/", GLOB_MARK, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], "/dir/"));
    globfree(&g);
    CHECK(glob("data", 0, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], "data"));
    globfree(&g);

    // Bracket pattern match.
    CHECK(glob("/dir/[cf]*", 0, NULL, &g) == 0);
    CHECK(g.gl_pathc == 2U);
    CHECK(!strcmp(g.gl_pathv[0], "/dir/console"));
    CHECK(!strcmp(g.gl_pathv[1], "/dir/fifo"));
    globfree(&g);

    // GLOB_DOOFFS + GLOB_APPEND (sorting applies only to each call).
    g.gl_offs = 2U;
    CHECK(glob("/dir/s*", GLOB_DOOFFS, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && g.gl_pathv[0] == NULL && g.gl_pathv[1] == NULL);
    CHECK(!strcmp(g.gl_pathv[2], "/dir/sub"));
    CHECK(glob("/dir/[af]*", GLOB_DOOFFS | GLOB_APPEND, NULL, &g) == 0);
    CHECK(g.gl_pathc == 3U && g.gl_pathv[5] == NULL);
    CHECK(!strcmp(g.gl_pathv[2], "/dir/sub"));
    CHECK(!strcmp(g.gl_pathv[3], "/dir/alpha.txt"));
    CHECK(!strcmp(g.gl_pathv[4], "/dir/fifo"));
    CHECK(glob("/dir/missing*", GLOB_DOOFFS | GLOB_APPEND, NULL, &g) == GLOB_NOMATCH);
    CHECK(g.gl_pathc == 3U);
    globfree(&g);

    // GLOB_NOMATCH vs GLOB_NOCHECK and empty pattern.
    CHECK(glob("/dir/*.c", 0, NULL, &g) == GLOB_NOMATCH);
    CHECK(glob("/dir/*.c", GLOB_NOCHECK, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], "/dir/*.c"));
    globfree(&g);
    CHECK(glob("", 0, NULL, &g) == GLOB_NOMATCH);
    CHECK(glob("", GLOB_NOCHECK, NULL, &g) == 0);
    CHECK(g.gl_pathc == 1U && !strcmp(g.gl_pathv[0], ""));
    globfree(&g);

    // Literal missing parent returns GLOB_NOMATCH (not GLOB_ABORTED).
    CHECK(glob("/missing/*", GLOB_ERR, test_glob_errcb, &g) == GLOB_NOMATCH);
        
    // GLOB_ERR and errfunc callback on opendir() failure.
    g_glob_err_path[0] = 0;
    g_glob_err_no = 0;
    CHECK(glob("/*", GLOB_ERR, test_glob_errcb, &g) == GLOB_ABORTED);
    CHECK(!strcmp(g_glob_err_path, "/"));
    CHECK(g_glob_err_no == ENOENT);
    globfree(&g);
        
    // GLOB_ERR and errfunc callback on readdir() failure.
    dir_fail_read = 1;
    g_glob_err_path[0] = 0;
    g_glob_err_no = 0;
    CHECK(glob("/dir/*", GLOB_ERR, test_glob_errcb, &g) == GLOB_ABORTED);
    CHECK(!strcmp(g_glob_err_path, "/dir"));
    CHECK(g_glob_err_no == EINVAL);
    dir_fail_read = 0;
    globfree(&g);
    return 0;
}

static int g_ftw_dirs;
static int g_ftw_dp;
static int g_ftw_ns;
static int g_ftw_files;
static int g_ftw_bad;
static int g_ftw_stop_after;
static int g_ftw_seen;

static int test_ftw_cb(const char* fpath, const struct stat* sb, int typeflag) {
    (void)sb;
    g_ftw_seen++;
    if (typeflag == FTW_D && !strcmp(fpath, "/dir")) {
        g_ftw_dirs++;
    } else if (typeflag == FTW_NS && !strncmp(fpath, "/dir/", 5U)) {
        g_ftw_ns++;
    } else if (typeflag == FTW_F && !strcmp(fpath, "data")) {
        g_ftw_files++;
    } else {
        g_ftw_bad++;
    }
    if (g_ftw_stop_after > 0 && g_ftw_seen >= g_ftw_stop_after) {
        return 17;
    }
    return 0;
}

static int test_nftw_cb(const char* fpath,
                        const struct stat* sb,
                        int typeflag,
                        struct FTW* ftwbuf) {
    (void)sb;
    if (typeflag == FTW_D && !strcmp(fpath, "/dir")) {
        if (ftwbuf->base != 1 || ftwbuf->level != 0) g_ftw_bad++;
        g_ftw_dirs++;
    } else if (typeflag == FTW_DP && !strcmp(fpath, "/dir")) {
        if (ftwbuf->base != 1 || ftwbuf->level != 0) g_ftw_bad++;
        g_ftw_dp++;
    } else if (typeflag == FTW_NS && !strncmp(fpath, "/dir/", 5U)) {
        if (ftwbuf->base != 5 || ftwbuf->level != 1) g_ftw_bad++;
        g_ftw_ns++;
    } else if (typeflag == FTW_F && !strcmp(fpath, "data")) {
        if (ftwbuf->base != 0 || ftwbuf->level != 0) g_ftw_bad++;
        g_ftw_files++;
    } else {
        g_ftw_bad++;
    }
    return 0;
}

static int test_ftw_header(void) {
    DIR* held = opendir("/dir");
    CHECK(held && ftw("/dir", test_ftw_cb, 1) == -1 && errno == EMFILE);
    CHECK(closedir(held) == 0);
    CHECK(ftw(NULL, test_ftw_cb, 4) == -1 && errno == EINVAL);
    CHECK(nftw("/dir", NULL, 4, 0) == -1 && errno == EINVAL);
    CHECK(nftw("/dir", test_nftw_cb, 4, 0x100) == -1 && errno == EINVAL);
    CHECK(ftw("/missing", test_ftw_cb, 4) == -1 && errno == ENOENT);

    // ftw() on single file and directory (mock stats of /dir/* return ENOENT -> FTW_NS).
    g_ftw_dirs = g_ftw_dp = g_ftw_ns = g_ftw_files = g_ftw_bad = 0;
    g_ftw_stop_after = g_ftw_seen = 0;
    CHECK(ftw("data", test_ftw_cb, 4) == 0);
    CHECK(g_ftw_files == 1 && g_ftw_bad == 0);

    g_ftw_dirs = g_ftw_dp = g_ftw_ns = g_ftw_files = g_ftw_bad = 0;
    g_ftw_seen = 0;
    CHECK(ftw("/dir", test_ftw_cb, 1) == 0);
    CHECK(g_ftw_dirs == 1 && g_ftw_ns == 5 && g_ftw_bad == 0);

    // Early stop propagation.
    g_ftw_dirs = g_ftw_ns = g_ftw_bad = g_ftw_seen = 0;
    g_ftw_stop_after = 3;
    CHECK(ftw("/dir", test_ftw_cb, 4) == 17 && g_ftw_seen == 3);
    g_ftw_stop_after = 0;

    // nftw() with FTW_DEPTH and FTW_CHDIR (cwd is already "/dir" in test_runtime).
    g_ftw_dirs = g_ftw_dp = g_ftw_ns = g_ftw_files = g_ftw_bad = 0;
    CHECK(nftw("/dir", test_nftw_cb, 1, FTW_DEPTH | FTW_PHYS | FTW_MOUNT) == 0);
    CHECK(g_ftw_dirs == 0 && g_ftw_dp == 1 && g_ftw_ns == 5 && g_ftw_bad == 0);

    g_ftw_dirs = g_ftw_dp = g_ftw_ns = g_ftw_files = g_ftw_bad = 0;
    CHECK(nftw("/dir", test_nftw_cb, 1, FTW_CHDIR) == 0);
    CHECK(g_ftw_dirs == 1 && g_ftw_ns == 5 && g_ftw_bad == 0);

    g_ftw_dirs = g_ftw_dp = g_ftw_ns = g_ftw_files = g_ftw_bad = 0;
    CHECK(nftw("data", test_nftw_cb, 1, 0) == 0);
    CHECK(g_ftw_files == 1 && g_ftw_bad == 0);
    return 0;
}

static int test_int_cmp(const void* a, const void* b) {
    int va = *(const int*)a;
    int vb = *(const int*)b;
    return (va > vb) - (va < vb);
}

static int g_twalk_vals[32];
static int g_twalk_count;
static int g_twalk_max_level;
static int g_twalk_endorder;
static int g_tdestroy_freed;

static void test_twalk_cb(const void* nodep, VISIT value, int level) {
    if (level > g_twalk_max_level) {
        g_twalk_max_level = level;
    }
    if (value == postorder || value == leaf) {
        const void* kp = *(const void* const*)nodep;
        if (g_twalk_count < 32) {
            g_twalk_vals[g_twalk_count++] = *(const int*)kp;
        }
    } else if (value == endorder) {
        g_twalk_endorder++;
    }
}

static void test_tdestroy_free(void* keyp) {
    (void)keyp;
    g_tdestroy_freed++;
}

static int test_search_header(void) {
    // lfind / lsearch.
    int arr[6] = { 10, 20, 30 };
    size_t nel = 3U;
    int k20 = 20, k40 = 40;
    CHECK(lfind(&k40, arr, &nel, sizeof(int), test_int_cmp) == NULL && nel == 3U);
    CHECK(lfind(&k20, arr, &nel, sizeof(int), test_int_cmp) == &arr[1]);
    CHECK(lsearch(&k20, arr, &nel, sizeof(int), test_int_cmp) == &arr[1] && nel == 3U);
    CHECK(lsearch(&k40, arr, &nel, sizeof(int), test_int_cmp) == &arr[3]);
    CHECK(nel == 4U && arr[3] == 40);

    // tsearch / tfind / twalk / tdelete (sorted insert verifies AVL balance).
    void* root = NULL;
    int vals[15];
    for (int i = 0; i < 15; i++) {
        vals[i] = i + 1;
        void* n = tsearch(&vals[i], &root, test_int_cmp);
        CHECK(n != NULL && *(const int* const*)n == &vals[i]);
    }
    int dup = 7;
    void* found = tsearch(&dup, &root, test_int_cmp);
    CHECK(found != NULL && *(const int* const*)found == &vals[6]);
    CHECK(tfind(&dup, &root, test_int_cmp) == found);
    int missing = 99;
    CHECK(tfind(&missing, &root, test_int_cmp) == NULL);

    g_twalk_count = 0;
    g_twalk_max_level = 0;
    g_twalk_endorder = 0;
    twalk(root, test_twalk_cb);
    CHECK(g_twalk_count == 15 && g_twalk_max_level <= 4 && g_twalk_endorder > 0);
    for (int i = 0; i < 15; i++) {
        CHECK(g_twalk_vals[i] == i + 1);
    }

    CHECK(tdelete(&missing, &root, test_int_cmp) == NULL);
    for (int i = 0; i < 15; i++) {
        CHECK(tdelete(&vals[i], &root, test_int_cmp) != NULL);
    }
    CHECK(root == NULL);

    // Explicit 2-child root deletion cases (immediate and deep successor).
    int t3[3] = { 2, 1, 3 };
    for (int i = 0; i < 3; i++) {
        CHECK(tsearch(&t3[i], &root, test_int_cmp) != NULL);
    }
    CHECK(tdelete(&t3[0], &root, test_int_cmp) != NULL);
    CHECK(tfind(&t3[0], &root, test_int_cmp) == NULL);
    CHECK(tfind(&t3[1], &root, test_int_cmp) != NULL);
    CHECK(tfind(&t3[2], &root, test_int_cmp) != NULL);
    g_tdestroy_freed = 0;
    tdestroy(root, test_tdestroy_free);
    CHECK(g_tdestroy_freed == 2);
    root = NULL;

    int t5[5] = { 10, 5, 20, 15, 25 };
    for (int i = 0; i < 5; i++) {
        CHECK(tsearch(&t5[i], &root, test_int_cmp) != NULL);
    }
    CHECK(tdelete(&t5[0], &root, test_int_cmp) != NULL);
    g_twalk_count = 0;
    twalk(root, test_twalk_cb);
    CHECK(g_twalk_count == 4 &&
          g_twalk_vals[0] == 5 && g_twalk_vals[1] == 15 &&
          g_twalk_vals[2] == 20 && g_twalk_vals[3] == 25);
    g_tdestroy_freed = 0;
    tdestroy(root, test_tdestroy_free);
    CHECK(g_tdestroy_freed == 4);

    // hcreate / hsearch / hdestroy.
    ENTRY e_miss = { "nope", NULL };
    CHECK(hsearch(e_miss, FIND) == NULL && errno == EINVAL);
    CHECK(hcreate(4U) != 0);
    char* hkeys[4] = { "alpha", "beta", "gamma", "delta" };
    int hvals[4]   = { 1, 2, 3, 4 };
    for (int i = 0; i < 4; i++) {
        ENTRY e = { hkeys[i], &hvals[i] };
        ENTRY* r = hsearch(e, ENTER);
        CHECK(r != NULL && r->data == &hvals[i]);
    }
    CHECK(hcreate(1U) == 0 && errno == EBUSY);
    ENTRY e_dup = { "beta", NULL };
    ENTRY* r_dup = hsearch(e_dup, ENTER);
    CHECK(r_dup != NULL && r_dup->data == &hvals[1]);
    ENTRY e_extra = { "epsilon", NULL };
    CHECK(hsearch(e_extra, ENTER) == NULL && errno == ENOMEM);
    ENTRY* r_find = hsearch((ENTRY){ "delta", NULL }, FIND);
    CHECK(r_find != NULL && *(int*)r_find->data == 4);
    CHECK(hsearch(e_miss, FIND) == NULL);
    hdestroy();
    hdestroy();

    // insque / remque.
    struct test_qnode {
        struct test_qnode* next;
        struct test_qnode* prev;
        int id;
    } q[3] = {
        { NULL, NULL, 1 },
        { NULL, NULL, 2 },
        { NULL, NULL, 3 }
    };
    insque(&q[0], NULL);
    insque(&q[2], &q[0]);
    insque(&q[1], &q[0]);
    CHECK(q[0].next == &q[1] && q[1].next == &q[2] && q[2].next == NULL);
    CHECK(q[2].prev == &q[1] && q[1].prev == &q[0] && q[0].prev == NULL);
    remque(&q[1]);
    CHECK(q[0].next == &q[2] && q[2].prev == &q[0]);
    remque(&q[0]);
    CHECK(q[2].prev == NULL && q[2].next == NULL);
    return 0;
}

int test_runtime(void) {
    char text[16];
    struct stat st;
    int ends[2];
    CHECK(pipe(ends) == 0 && ends[0] == 8 && ends[1] == 9);
    CHECK(fstat(ends[0], &st) == 0 && S_ISFIFO(st.st_mode));
    CHECK(write(ends[1], "x", 1) < 0 && errno == EPIPE);
    CHECK(getppid() == 23);
    CHECK(dup(27) == -1 && errno == EBADF);
    CHECK(fdopen(6, "w") == NULL && errno == EINVAL);
    CHECK(!isatty(0) && errno == ENOTTY);
    CHECK(isatty(6));
    CHECK(!isatty(27) && errno == EBADF);
    CHECK(fsync(27) == -1 && errno == EBADF);
    CHECK(fdopen(27, "r") == NULL && errno == EBADF);
    CHECK(fputs("go?", stdout) >= 0 && !written);
    CHECK(getchar() == EOF && prompt_seen && feof(stdin));

    CHECK(mkdir("/dir", 0755) == 0);
    CHECK(mkdir("/dir", 0755) == -1 && errno == EEXIST);
    CHECK(stat("/dir", &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(unlink("/dir") == -1 && errno == EISDIR);
    CHECK(rmdir("data") == -1 && errno == ENOTDIR);
    CHECK(chdir("/dir") == 0);
    CHECK(chdir("/missing") == -1 && errno == ENOENT);
    CHECK(!getcwd(text, 4) && errno == ERANGE);
    CHECK(getcwd(text, 5) == text && !strcmp(text, "/dir"));
    char* path = getcwd(NULL, 0);
    CHECK(path && !strcmp(path, "/dir"));
    free(path);

    char* user = getenv("USER");
    CHECK(user && !strcmp(user, "jos"));
    CHECK(setenv("TEST", "one", 1) == 0);
    CHECK(setenv("TEST", "two", 0) == 0 && !strcmp(getenv("TEST"), "one"));
    CHECK(!strcmp(user, "jos"));
    CHECK(setenv("TEST", "two", 1) == 0 && !strcmp(getenv("TEST"), "two"));
    CHECK(unsetenv("TEST") == 0 && !getenv("TEST"));
    CHECK(setenv("A=B", "v", 1) == -1 && errno == EINVAL);
    CHECK(system(NULL) != 0 && system("echo hello") == 7);
    char too_long[SYS_ARG_MAX + 1U];
    memset(too_long, 'x', SYS_ARG_MAX);
    too_long[SYS_ARG_MAX] = 0;
    CHECK(system(too_long) == -1 && errno == E2BIG);

    CHECK(!fopen("data", "r++") && errno == EINVAL);
    CHECK(!fopen("data", "ax") && errno == EINVAL);
    FILE* fp = fopen("data", "w+");
    CHECK(fp && fileno(fp) == 3);
    CHECK(fprintf(fp, "%s %d", "abc", 42) == 6);
    CHECK(ftell(fp) == 6 && fflush(fp) == 0);
    CHECK(fstat(3, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 6);
    rewind(fp);
    CHECK(fgetc(fp) == 'a' && ftell(fp) == 1);
    CHECK(fflush(fp) == 0 && pos == 1);
    rewind(fp);
    CHECK(fgetc(fp) == 'a');
    CHECK(fseeko(fp, INT64_MIN, SEEK_CUR) == -1 && errno == EOVERFLOW);
    CHECK(ungetc('a', fp) == 'a' && ftell(fp) == 0);
    int number = 0;
    CHECK(fscanf(fp, "%15s %d", text, &number) == 2 && number == 42 && !strcmp(text, "abc"));
    CHECK(feof(fp));
    size_t before = reads;
    CHECK(fgetc(fp) == EOF && fread(text, 1, 1, fp) == 0 && reads == before);
    rewind(fp);
    CHECK(!feof(fp) && fread(text, 2, 3, fp) == 3 && !memcmp(text, "abc 42", 6));
    CHECK(dup(3) == 4 && fcntl(3, F_DUPFD, 8) == 8 && dup2(3, 5) == 5);
    CHECK(ftruncate(3, -1) == -1 && errno == EINVAL);
    CHECK(ftruncate(3, 1) == 0 && length == 1 && pos == 6);
    CHECK(fclose(fp) == 0);
    CHECK(truncate("data", 4) == 0 && length == 4 && !opened && file[1] == 0);
    CHECK(truncate("data", 100) == -1 && errno == EFBIG && !opened);
    CHECK(fstat(3, &st) == -1 && errno == EBADF);

    fp = tmpfile();
    CHECK(fp && opened && !named);
    char small[4];
    CHECK(setvbuf(fp, small, _IOFBF, sizeof(small)) == 0);
    fail_write = 1;
    CHECK(fputs("abc", fp) >= 0);
    CHECK(fflush(fp) == EOF && ferror(fp) && errno == EFBIG && pos == 2);
    fail_write = 0;
    clearerr(fp);
    CHECK(fflush(fp) == 0 && length == 3 && !memcmp(file, "abc", 3));
    rewind(fp);
    CHECK(fread(text, 1, 3, fp) == 3 && !memcmp(text, "abc", 3));
    CHECK(freopen(NULL, "w+", fp) == fp && length == 0 && pos == 0);
    CHECK(!fclose(fp) && !opened && !named);

    int rc;
    if ((rc = test_assert_header()) != 0)             return rc;
    if ((rc = test_inttypes_macros()) != 0)           return rc;
    if ((rc = test_dirent_runtime()) != 0)            return rc;
    if ((rc = test_header_smoke()) != 0)              return rc;
    if ((rc = test_freestanding_headers()) != 0)      return rc;
    if ((rc = test_stdbit_header()) != 0)             return rc;
    if ((rc = test_stdckdint_header()) != 0)          return rc;
    if ((rc = test_posix_header_only()) != 0)         return rc;
    if ((rc = test_core_freestanding_headers()) != 0) return rc;
    if ((rc = test_stdatomic_header()) != 0)          return rc;
    if ((rc = test_cdefs_and_queue_headers()) != 0)   return rc;
    if ((rc = test_elf_and_unix_constants()) != 0)    return rc;
    if ((rc = test_strings_header()) != 0)            return rc;
    if ((rc = test_locale_header()) != 0)             return rc;
    if ((rc = test_utsname_header()) != 0)            return rc;
    if ((rc = test_err_header()) != 0)                return rc;
    if ((rc = test_setjmp_header()) != 0)             return rc;
    if ((rc = test_fenv_header()) != 0)               return rc;
    if ((rc = test_wait_header()) != 0)               return rc;
    if ((rc = test_spawn_header()) != 0)              return rc;
    if ((rc = test_uio_header()) != 0)                return rc;
    if ((rc = test_fnmatch_header()) != 0)            return rc;
    if ((rc = test_glob_header()) != 0)               return rc;
    if ((rc = test_ftw_header()) != 0)                return rc;
    if ((rc = test_search_header()) != 0)             return rc;
    return 0;
}
