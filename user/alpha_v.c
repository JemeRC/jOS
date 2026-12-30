// File: ./user/alpha_v.c
// Run from /bin/hello in an actual user address space during boot.
#include "jos_user.h"
#include <errno.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int alpha_v_smoke(void) {
    // Exercise page allocation, release, zeroing and rejection of an invalid
    // break before malloc takes ownership of the heap.
    void* start = sbrk(0);
    if ((uintptr_t)start != SYS_HEAP_BASE || sbrk(8192) != start) return 30;
    volatile unsigned char* raw = start;
    raw[4097] = 123;
    if (brk(start) || sbrk(8192) != start || raw[4097] != 0 || brk(start)) return 31;
    if (brk((void*)(uintptr_t)(SYS_HEAP_LIMIT + 1U)) != -1 || sbrk(0) != start) return 32;

    const size_t size = 128U * 1024U;
    unsigned char* p = malloc(size);
    if (!p) return 33;
    for (size_t i = 0; i < size; i += 4096) p[i] = (unsigned char)(1 + i / 4096);
    unsigned char* q = realloc(p, size * 2U);
    if (!q) return 34;
    for (size_t i = 0; i < size; i += 4096)
        if (q[i] != (unsigned char)(1 + i / 4096)) return 35;
    uintptr_t peak = (uintptr_t)sbrk(0);
    free(q);
    if ((uintptr_t)sbrk(0) >= peak) return 36;

    int ends[2];
    struct stat st;
    if (pipe(ends) || fstat(ends[0], &st) || !S_ISFIFO(st.st_mode)) return 37;
    errno = 0;
    if (lseek(ends[0], 0, SEEK_CUR) != -1 || errno != ESPIPE) return 41;
    int alias = dup(ends[1]);
    if (alias < 0 || close(ends[1]) || write(alias, "abc", 3) != 3 || close(alias)) return 38;
    char data[8];
    if (read(ends[0], data, sizeof(data)) != 3 || memcmp(data, "abc", 3) ||
        read(ends[0], data, 1) != 0 || close(ends[0])) return 39;
    errno = 0;
    if (pipe(ends) || close(ends[0]) || write(ends[1], "x", 1) != -1 ||
        errno != EPIPE || close(ends[1])) return 40;

    // Check the real SYS_WAIT contract. The child may already have exited.
    char* args[] = { "sleep", "0", NULL };
    pid_t pid;
    if (posix_spawn(&pid, "/bin/sleep", NULL, NULL, args, NULL)) return 42;
    int status = -1;
    pid_t got = waitpid(-1, &status, WNOHANG);
    if (got == 0) {
        if (status != -1) return 43;
        got = wait(&status);
    }
    if (got != pid || !WIFEXITED(status) || WEXITSTATUS(status)) return 44;
    errno = 0;
    if (waitpid(pid, NULL, WNOHANG) != -1 || errno != ECHILD) return 45;
    return 0;
}