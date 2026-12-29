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

int unlink(const char* pathname) {
    long ret = sys_unlink(pathname);
    if (ret < 0L) {
        return (int)__jlibc_fail(ret);
    }
    return 0;
}

int rmdir(const char* pathname) {
    // Delegates to SYS_UNLINK (relies on kernel VFS returning ENOTEMPTY for
    // non-empty directories). Add explicit directory check once SYS_STAT is
    // wired if strict ENOTDIR rejection on regular files is required.
    return unlink(pathname);
}

int truncate(const char* path, off_t length) {
    // Awaits kernel SYS_TRUNCATE support.
    (void)path;
    (void)length;
    errno = ENOSYS;
    return -1;
}

int ftruncate(int fd, off_t length) {
    // Awaits kernel SYS_FTRUNCATE support.
    (void)fd;
    (void)length;
    errno = ENOSYS;
    return -1;
}

int fsync(int fd) {
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    // RAM-backed tmpfs/devfs requires no disk flush; awaits persistent storage.
    return 0;
}

int dup(int oldfd) {
    // Awaits kernel SYS_DUP support.
    (void)oldfd;
    errno = ENOSYS;
    return -1;
}

int dup2(int oldfd, int newfd) {
    // Awaits kernel SYS_DUP2 support.
    (void)oldfd;
    (void)newfd;
    errno = ENOSYS;
    return -1;
}

int pipe(int pipefd[2]) {
    // Awaits kernel SYS_PIPE support.
    (void)pipefd;
    errno = ENOSYS;
    return -1;
}

int isatty(int fd) {
    if (fd < 0) {
        errno = EBADF;
        return 0;
    }
    // Provisional heuristic before pipes/redirection exist: descriptors 0..2
    // map to the interactive devfs console at process startup.
    if (fd == STDIN_FILENO || fd == STDOUT_FILENO || fd == STDERR_FILENO) {
        return 1;
    }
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

    int open_flags = O_RDONLY;
    if ((mode & R_OK) && (mode & W_OK)) {
        open_flags = O_RDWR;
    } else if (mode & W_OK) {
        open_flags = O_WRONLY;
    }

    // Provisional check via open() (never O_CREAT/O_TRUNC) until wired to
    // SYS_STAT / SYS_ACCESS; execute permission bits are not tracked yet.
    int saved_errno = errno;
    int fd = open(pathname, open_flags);
    if (fd >= 0) {
        (void)close(fd);
        errno = saved_errno;
        return 0;
    }

    int err = errno;
    if (mode == F_OK && (err == EISDIR || err == EACCES)) {
        errno = saved_errno;
        return 0;
    }
    errno = err;
    return -1;
}


// ==============================================================================
// 2. WORKING DIRECTORY
// ==============================================================================

char* getcwd(char* buf, size_t size) {
    // Awaits per-task cwd and SYS_GETCWD in kernel; always reports "/".
    if (buf == NULL || size == 0U) {
        errno = EINVAL;
        return NULL;
    }
    if (size < 2U) {
        errno = ERANGE;
        return NULL;
    }

    buf[0] = '/';
    buf[1] = '\0';
    return buf;
}

int chdir(const char* path) {
    // Awaits kernel SYS_CHDIR support.
    (void)path;
    errno = ENOSYS;
    return -1;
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
    // Awaits parent-process tracking / SYS_GETPPID in kernel.
    return 0;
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
        (void)sys_sleep_ms(ms);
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