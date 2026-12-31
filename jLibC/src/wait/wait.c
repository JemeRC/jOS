// File: ./jLibC/src/wait/wait.c
// ==============================================================================
// jLibC Process Wait Implementation
// ==============================================================================

#include <sys/wait.h>
#include <errno.h>
#include <internal/errno_internal.h>
#include <internal/syscalls.h>
#include <stddef.h>

pid_t waitpid(pid_t pid, int* wstatus, int options) {
    const int known_opts = WNOHANG | WUNTRACED | WCONTINUED;
    if ((options & ~known_opts) != 0) {
        errno = EINVAL;
        return -1;
    }
    if ((options & ~WNOHANG) != 0 || pid == 0 || pid < -1) {
        // jOS SYS_WAIT currently blocks on a specific PID (or -1) without
        // non-blocking or process-group/job-control support.
        errno = ENOSYS;
        return -1;
    }

    // Always pass a valid local buffer so waitpid(pid, NULL, 0) cannot fault
    // inside SYS_WAIT, and failed waits never overwrite *wstatus.
    int raw_status = 0;
    long rc = sys_wait_flags((int)pid, &raw_status,
                             (options & WNOHANG) ? SYS_WAIT_NOHANG : 0U);
    if (rc == 0) return 0; // A running child has no status to report.
    if (rc < 0) {
        if (rc == SYS_ERR_NOENT) {
            errno = ECHILD;
            return -1;
        }
        return (pid_t)__jlibc_fail(rc);
    }

    if (wstatus != NULL) {
        *wstatus = W_EXITCODE(raw_status & 0xFF, 0);
    }
    return (pid_t)rc;
}

pid_t wait(int* wstatus) {
    return waitpid(-1, wstatus, 0);
}
