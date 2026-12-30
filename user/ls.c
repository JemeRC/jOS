// File: ./user/ls.c
#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int put_u64(uint64_t val) {
    char buf[20];
    size_t len = 0;
    do {
        buf[len++] = (char)('0' + (val % 10U));
        val /= 10U;
    } while (val != 0U);

    while (len > 0U) {
        if (putchar(buf[--len]) == EOF) return -1;
    }
    return 0;
}

static char* join_path(const char* dir, const char* name) {
    size_t dir_len  = strlen(dir);
    size_t name_len = strlen(name);
    int need_slash  = (dir_len > 0U && dir[dir_len - 1U] != '/');
    size_t extra    = (size_t)need_slash + 1U;

    if (dir_len > SIZE_MAX - extra || name_len > SIZE_MAX - extra - dir_len) {
        return NULL;
    }

    char* full = malloc(dir_len + extra + name_len);
    if (!full) return NULL;

    memcpy(full, dir, dir_len);
    size_t pos = dir_len;
    if (need_slash) full[pos++] = '/';
    memcpy(full + pos, name, name_len);
    full[pos + name_len] = '\0';
    return full;
}

static void report_error(const char* prefix, const char* arg) {
    (void)fputs(prefix, stderr);
    if (arg) (void)fputs(arg, stderr);
    (void)fputc('\n', stderr);
}

int main(int argc, char** argv) {
    const char* path = (argc > 1 && argv[1][0] != '\0') ? argv[1] : ".";

    DIR* dir = opendir(path);
    if (!dir) {
        report_error("ls: cannot open ", path);
        return 1;
    }

    int failed        = 0;
    int read_failed   = 0;
    int output_failed = 0;

    for (;;) {
        errno = 0;
        struct dirent* ent = readdir(dir);
        if (!ent) {
            if (errno != 0) read_failed = 1;
            break;
        }

        char* full = join_path(path, ent->d_name);
        if (!full) {
            report_error("ls: out of memory", NULL);
            failed = 1;
            break;
        }

        struct stat st;
        int st_rc = stat(full, &st);
        free(full);

        if (st_rc < 0) {
            report_error("ls: cannot stat ", ent->d_name);
            failed = 1;
            break;
        }

        if (fputs(ent->d_name, stdout) == EOF) {
            output_failed = 1;
            break;
        }
        if (S_ISDIR(st.st_mode)) {
            if (fputs("/\n", stdout) == EOF) {
                output_failed = 1;
                break;
            }
        } else {
            uint64_t size = (st.st_size > 0) ? (uint64_t)st.st_size : 0U;
            if (fputs("  (", stdout) == EOF ||
                put_u64(size) < 0 ||
                fputs(" B)\n", stdout) == EOF) {
                output_failed = 1;
                break;
            }
        }
    }

    if (fflush(stdout) == EOF) output_failed = 1;
    int close_failed = (closedir(dir) < 0);

    if (output_failed) {
        report_error("ls: output failed", NULL);
        return 1;
    }
    if (read_failed) {
        report_error("ls: cannot read directory", NULL);
        return 1;
    }
    if (failed || close_failed) return 1;
    return 0;
}