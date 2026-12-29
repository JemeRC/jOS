// File: ./jLibC/src/unistd/unistd.c
// ==============================================================================
// jLibC POSIX System Services Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Implements POSIX file I/O, process lifecycle, and sleep wrappers
//              over the existing jOS syscall ABI (via internal/syscalls.h).
//              Calls whose kernel syscalls do not exist yet return -1 with
//              errno = ENOSYS (or minimal provisional behavior noted inline).
// ==============================================================================

#include <unistd.h>

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

// ==============================================================================
// 0. COMPILE-TIME ABI ALIGNMENT CHECKS
// ==============================================================================
// Guarantees unistd.h descriptor and seek constants stay synchronized with the
// kernel syscall_abi.h definitions exposed through internal/syscalls.h.

_Static_assert(STDIN_FILENO  == SYS_FD_STDIN,  "STDIN_FILENO mismatch");
_Static_assert(STDOUT_FILENO == SYS_FD_STDOUT, "STDOUT_FILENO mismatch");
_Static_assert(STDERR_FILENO == SYS_FD_STDERR, "STDERR_FILENO mismatch");
_Static_assert(SEEK_SET      == SYS_SEEK_SET,  "SEEK_SET mismatch");
_Static_assert(SEEK_CUR      == SYS_SEEK_CUR,  "SEEK_CUR mismatch");
_Static_assert(SEEK_END      == SYS_SEEK_END,  "SEEK_END mismatch");


// ==============================================================================
// 1. FILE DESCRIPTOR & FILESYSTEM I/O
// ==============================================================================

ssize_t read(int fd, void* buf, size_t count) {
    long ret = sys_read(fd, buf, (UINT64)count);
    if (ret < 0L) {
        return (ssize_t)__jlibc_fail(ret);
    }
    return (ssize_t)ret;
}

ssize_t write(int fd, const void* buf, size_t count) {
    long ret = sys_write(fd, buf, (UINT64)count);
    if (ret < 0L) {
        return (ssize_t)__jlibc_fail(ret);
    }
    return (ssize_t)ret;
}

int close(int fd) {
    long ret = sys_close(fd);
    if (ret < 0L) {
        return (int)__jlibc_fail(ret);
    }
    return 0;
}

off_t lseek(int fd, off_t offset, int whence) {
    long ret = sys_seek(fd, (long)offset, whence);
    if (ret < 0L) {
        return (off_t)__jlibc_fail(ret);
    }
    return (off_t)ret;
}

static int remove_node(const char* path, int directory) {
    if (!path) {
        errno = EFAULT;
        return -1;
    }
    SysStat st;
    long rc = sys_stat(path, &st);
    if (rc < 0) return (int)__jlibc_fail(rc);
    if (directory != (st.type == SYS_NODE_DIR)) {
        errno = directory ? ENOTDIR : EISDIR;
        return -1;
    }
    rc = sys_unlink(path);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

int unlink(const char* pathname) {
    return remove_node(pathname, 0);
}

int rmdir(const char* pathname) {
    return remove_node(pathname, 1);
}

int truncate(const char* path, off_t length) {
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    int fd = open(path, O_WRONLY);
    if (fd < 0) return -1;
    int rc = ftruncate(fd, length);
    int saved = errno;
    int closed = close(fd);
    if (rc < 0) {
        errno = saved;
        return -1;
    }
    return closed;
}

int ftruncate(int fd, off_t length) {
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    long rc = sys_ftruncate(fd, (long)length);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

int fsync(int fd) {
    // tmpfs has no pending disk writes, but the descriptor must be valid.
    SysStat st;
    long rc = sys_fstat(fd, &st);
    if (rc < 0) return (int)__jlibc_fail(rc);
    if (st.type == SYS_NODE_DEV) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int dup(int oldfd) {
    return fcntl(oldfd, F_DUPFD, 0);
}

int dup2(int oldfd, int newfd) {
    long rc = sys_dup2(oldfd, newfd);
    return rc < 0 ? (int)__jlibc_fail(rc) : (int)rc;
}

int pipe(int pipefd[2]) {
    // Awaits kernel SYS_PIPE support.
    (void)pipefd;
    errno = ENOSYS;
    return -1;
}

int isatty(int fd) {
    SysStat st, console;
    long rc = sys_fstat(fd, &st);
    if (rc < 0) {
        __jlibc_fail(rc);
        return 0;
    }
    // Background tasks start with /dev/null on fd 0. A console can also
    // be opened on an arbitrary descriptor.
    if (st.type == SYS_NODE_DEV && sys_stat("/dev/console", &console) == SYS_OK &&
        st.ino == console.ino) return 1;
    errno = ENOTTY;
    return 0;
}

int access(const char* pathname, int mode) {
    if (pathname == NULL) {
        errno = EFAULT;
        return -1;
    }
    if ((mode & ~(R_OK | W_OK | X_OK)) != 0) {
        errno = EINVAL;
        return -1;
    }
    SysStat st;
    long rc = sys_stat(pathname, &st);
    if (rc < 0L) {
        return (int)__jlibc_fail(rc);
    }
    return 0;
}

// ==============================================================================
// 2. WORKING DIRECTORY
// ==============================================================================

char* getcwd(char* buf, size_t size) {
    if (buf == NULL) {
        char path[SYS_PATH_MAX];
        char* result = getcwd(path, sizeof(path));
        if (!result) return NULL;
        size_t need = strlen(path) + 1U;
        if (size && size < need) {
            errno = ERANGE;
            return NULL;
        }
        result = malloc(size ? size : need);
        if (result) memcpy(result, path, need);
        return result;
    }
    if (size == 0U) {
        errno = EINVAL;
        return NULL;
    }
    long rc = sys_getcwd(buf, (UINT64)size);
    if (rc < 0L) {
        // SYS_GETCWD reports a short destination buffer with SYS_ERR_NAMETOOLONG;
        // POSIX getcwd() specifies ERANGE for that case.
        errno = (rc == SYS_ERR_NAMETOOLONG) ? ERANGE : __jlibc_sys_to_errno(rc);
        return NULL;
    }
    return buf;
}

int chdir(const char* path) {
    if (path == NULL) {
        errno = EFAULT;
        return -1;
    }
    long rc = sys_chdir(path);
    if (rc < 0L) {
        return (int)__jlibc_fail(rc);
    }
    return 0;
}

// ==============================================================================
// 3. PROCESS IDENTITY & LIFECYCLE
// ==============================================================================

JOS_JLIBC_NORETURN void _exit(int status) {
    (void)sys_exit(status);
    for (;;) {
        // Guard in case sys_exit is not annotated noreturn in jos_user.h.
    }
}

pid_t getpid(void) {
    return (pid_t)sys_getpid();
}

pid_t getppid(void) {
    long rc = sys_getppid();
    return rc < 0 ? (pid_t)__jlibc_fail(rc) : (pid_t)rc;
}

pid_t fork(void) {
    // Awaits kernel SYS_FORK support (jOS currently exposes SYS_SPAWN).
    errno = ENOSYS;
    return -1;
}

int execv(const char* path, char* const argv[]) {
    return execve(path, argv, NULL);
}

int execve(const char* pathname, char* const argv[], char* const envp[]) {
    // Awaits kernel SYS_EXECVE support.
    (void)pathname;
    (void)argv;
    (void)envp;
    errno = ENOSYS;
    return -1;
}

int execvp(const char* file, char* const argv[]) {
    // Awaits kernel SYS_EXECVE and environment PATH support.
    (void)file;
    (void)argv;
    errno = ENOSYS;
    return -1;
}


// ==============================================================================
// 4. SLEEP & PROGRAM BREAK
// ==============================================================================

unsigned int sleep(unsigned int seconds) {
    if (seconds > 0U) {
        (void)sys_sleep_ms((UINT64)seconds * 1000ULL);
    }
    return 0U;
}

int usleep(unsigned int usec) {
    if (usec > 0U) {
        // jOS timer exposes millisecond granularity (SYS_SLEEP_MS); round up.
        UINT64 ms = ((UINT64)usec + 999ULL) / 1000ULL;
        long rc = sys_sleep_ms(ms);
        if (rc < 0) return (int)__jlibc_fail(rc);
    }
    return 0;
}

void* sbrk(intptr_t increment) {
    // Awaits kernel SYS_BRK / VMA growth support.
    (void)increment;
    errno = ENOSYS;
    return (void*)(intptr_t)(-1);
}

int brk(void* addr) {
    // Awaits kernel SYS_BRK / VMA growth support.
    (void)addr;
    errno = ENOSYS;
    return -1;
}
