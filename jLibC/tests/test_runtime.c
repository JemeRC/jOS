// Exercise the real jLibC interfaces with a deterministic, in-memory jOS ABI.
// This file is compiled with the public headers and host_prefix.h, like jLibC.
#include <internal/syscalls.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

static SysEnvVar env[SYS_ENV_MAX] = { { "USER", "jos" } };
static const char* cwd = "/";
static char file[64], output[32];
static size_t pos, length, written, reads;
static int opened, created, spawned, prompt_seen, named, fail_write;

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
            if (a != 3 || !opened) return SYS_ERR_BADF;
            opened = 0;
            return SYS_OK;
        case SYS_WRITE: {
            if (a == 9) return SYS_ERR_PIPE;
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
            if (!spawned || a != 42) return SYS_ERR_NOENT;
            *(int*)b = 7;
            return 42;
        default: return SYS_ERR_NOSYS;
    }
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
    return 0;
}
