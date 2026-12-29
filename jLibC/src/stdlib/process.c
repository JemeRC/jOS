// File: ./jLibC/src/stdlib/process.c
// ==============================================================================
// jLibC Process Control and Environment Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements abort(), exit(), _Exit(), LIFO atexit() handler
//              registration, and placeholders for getenv()/system() awaiting
//              environment-block and shell-exec support in jOS.
// ==============================================================================

#include <stdlib.h>
#include <stdio/stdio_internal.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <internal/syscalls.h>

// ==============================================================================
// 0. ATEXIT HANDLER TABLE
// ==============================================================================

#define JLIBC_ATEXIT_MAX 32U

static void (*g_atexit_funcs[JLIBC_ATEXIT_MAX])(void);
static size_t g_atexit_count = 0U;
static int    g_exiting      = 0;


// ==============================================================================
// 1. PROCESS TERMINATION & ENVIRONMENT
// ==============================================================================

int atexit(void (*func)(void)) {
    if (func == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (g_atexit_count >= JLIBC_ATEXIT_MAX) {
        errno = ENOMEM;
        return -1;
    }

    g_atexit_funcs[g_atexit_count++] = func;
    return 0;
}

JOS_JLIBC_NORETURN void _Exit(int status) {
    _exit(status);
}

JOS_JLIBC_NORETURN void abort(void) {
    // 128 + SIGABRT (6) follows standard Unix termination status conventions.
    _exit(134);
}

JOS_JLIBC_NORETURN void exit(int status) {
    if (!g_exiting) {
        g_exiting = 1;

        // Pop before invoking so handlers registered from inside a handler run
        // next in LIFO order without risking repeated invocation of the same one.
        while (g_atexit_count > 0U) {
            void (*fn)(void) = g_atexit_funcs[--g_atexit_count];
            g_atexit_funcs[g_atexit_count] = NULL;
            if (fn != NULL) {
                fn();
            }
        }

        // Flush all buffered output streams; the kernel closes open fds on exit.
        (void)fflush(NULL);
        __jlibc_close_tmpfiles();
    }

    _Exit(status);
}

char* getenv(const char* name) {
    if (name == NULL || name[0] == '\0') {
        return NULL;
    }
    static SysEnvVar entry;
    for (UINT32 i = 0U; i < SYS_ENV_MAX; i++) {
        if (sys_env_get(i, &entry) < 0L) {
            return NULL;
        }
        if (entry.name[0] != '\0' && strcmp(entry.name, name) == 0) {
            return entry.value;
        }
    }
    return NULL;
}

int system(const char* command) {
    // Per ISO C, return 0 when no command processor is available yet.
    if (command == NULL) {
        return 0;
    }
    errno = ENOSYS;
    return -1;
}