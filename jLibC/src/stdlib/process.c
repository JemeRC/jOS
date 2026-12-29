// File: ./jLibC/src/stdlib/process.c
// ==============================================================================
// jLibC Process Control and Environment Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Process termination, inherited environment and shell commands.
// ==============================================================================

#include <stdlib.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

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
    }

    _Exit(status);
}

// Cache one value per slot so looking up another name does not overwrite
// previously returned values. Each lookup still queries the current task.
static int find_env(const char* name, char** value) {
    static SysEnvVar slots[SYS_ENV_MAX];
    if (!name || !*name || strchr(name, '=')) {
        errno = EINVAL;
        return -1;
    }
    for (UINT32 i = 0U; i < SYS_ENV_MAX; i++) {
        long rc = sys_env_get(i, &slots[i]);
        if (rc < 0) return (int)__jlibc_fail(rc);
        if (!strcmp(slots[i].name, name)) {
            *value = slots[i].value;
            return 1;
        }
    }
    return 0;
}

char* getenv(const char* name) {
    char* value = NULL;
    return find_env(name, &value) == 1 ? value : NULL;
}

int setenv(const char* name, const char* value, int overwrite) {
    if (!name || !*name || strchr(name, '=') || !value) {
        errno = EINVAL;
        return -1;
    }
    if (!overwrite) {
        char* old;
        int found = find_env(name, &old);
        if (found != 0) return found < 0 ? -1 : 0;
    }
    long rc = sys_env_set(name, value);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

int unsetenv(const char* name) {
    if (!name || !*name || strchr(name, '=')) {
        errno = EINVAL;
        return -1;
    }
    long rc = sys_env_set(name, NULL);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

int system(const char* command) {
    if (!command) {
        SysStat st;
        return sys_stat("/bin/sh", &st) == SYS_OK && st.type == SYS_NODE_FILE;
    }
    // A shell command travels in one argv entry, including its terminator.
    if (strnlen(command, SYS_ARG_MAX) == SYS_ARG_MAX) {
        errno = E2BIG;
        return -1;
    }
    const char* const args[] = { "sh", "-c", command, NULL };
    long pid = sys_spawn("/bin/sh", args);
    if (pid < 0) return (int)__jlibc_fail(pid);
    int status;
    long rc = sys_wait((int)pid, &status);
    if (rc < 0) return (int)__jlibc_fail(rc);
    return status;
}
