// File: ./user/jos_user.h
// ==============================================================================
// jOS Freestanding User-Space Syscall Stubs
// Target:      x86_64 (int 0x80), AArch64 (svc #0), RISC-V 64 (ecall)
// ==============================================================================

#ifndef JOS_USER_H
#define JOS_USER_H

#include <syscall_abi.h>

// Host tests use the same argument packing and replace only the trap.
#ifdef JOS_SYSCALL_DISPATCH
long JOS_SYSCALL_DISPATCH(UINT64, UINT64, UINT64, UINT64, UINT64, UINT64, UINT64);
#define sys_call6 JOS_SYSCALL_DISPATCH
#else
static inline long sys_call6(UINT64 num, UINT64 a0, UINT64 a1, UINT64 a2,
                             UINT64 a3, UINT64 a4, UINT64 a5) {
#if defined(__x86_64__)
    long ret;
    register UINT64 r10 __asm__("r10") = a3;
    register UINT64 r8  __asm__("r8")  = a4;
    register UINT64 r9  __asm__("r9")  = a5;
    __asm__ __volatile__(
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "D"(a0), "S"(a1), "d"(a2), "r"(r10), "r"(r8), "r"(r9)
        : "memory"
    );
    return ret;
#elif defined(__aarch64__)
    register UINT64 x8 __asm__("x8") = num;
    register UINT64 x0 __asm__("x0") = a0;
    register UINT64 x1 __asm__("x1") = a1;
    register UINT64 x2 __asm__("x2") = a2;
    register UINT64 x3 __asm__("x3") = a3;
    register UINT64 x4 __asm__("x4") = a4;
    register UINT64 x5 __asm__("x5") = a5;
    __asm__ __volatile__(
        "svc #0"
        : "+r"(x0)
        : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
        : "memory"
    );
    return (long)x0;
#elif defined(__riscv) || defined(__riscv__)
    register UINT64 r_a7 __asm__("a7") = num;
    register UINT64 r_a0 __asm__("a0") = a0;
    register UINT64 r_a1 __asm__("a1") = a1;
    register UINT64 r_a2 __asm__("a2") = a2;
    register UINT64 r_a3 __asm__("a3") = a3;
    register UINT64 r_a4 __asm__("a4") = a4;
    register UINT64 r_a5 __asm__("a5") = a5;
    __asm__ __volatile__(
        "ecall"
        : "+r"(r_a0)
        : "r"(r_a7), "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a4), "r"(r_a5)
        : "memory"
    );
    return (long)r_a0;
#endif
}

#endif

__attribute__((noreturn))
static inline void sys_exit(int code) {
    sys_call6(SYS_EXIT, (UINT64)(long)code, 0, 0, 0, 0, 0);
    while (1) {}
}

static inline long sys_write(int fd, const void* buf, UINT64 len) {
    return sys_call6(SYS_WRITE, (UINT64)(long)fd, (UINT64)(unsigned long)buf, len, 0, 0, 0);
}

static inline long sys_read(int fd, void* buf, UINT64 len) {
    return sys_call6(SYS_READ, (UINT64)(long)fd, (UINT64)(unsigned long)buf, len, 0, 0, 0);
}

static inline long sys_open(const char* path, UINT32 flags) {
    return sys_call6(SYS_OPEN, (UINT64)(unsigned long)path, (UINT64)flags, 0, 0, 0, 0);
}

static inline long sys_close(int fd) {
    return sys_call6(SYS_CLOSE, (UINT64)(long)fd, 0, 0, 0, 0, 0);
}

static inline long sys_seek(int fd, long offset, int whence) {
    return sys_call6(SYS_SEEK, (UINT64)(long)fd, (UINT64)offset, (UINT64)(long)whence, 0, 0, 0);
}

static inline long sys_stat(const char* path, SysStat* out) {
    return sys_call6(SYS_STAT, (UINT64)(unsigned long)path, (UINT64)(unsigned long)out, 0, 0, 0, 0);
}

static inline long sys_brk(UINT64 address) {
    return sys_call6(SYS_BRK, address, 0, 0, 0, 0, 0);
}

static inline long sys_pipe(int fds[2]) {
    return sys_call6(SYS_PIPE, (UINT64)fds, 0, 0, 0, 0, 0);
}

static inline long sys_ftruncate(int fd, long length) {
    return sys_call6(SYS_FTRUNCATE, (UINT64)(long)fd, (UINT64)length, 0, 0, 0, 0);
}

static inline long sys_fcntl(int fd, int cmd, int arg) {
    return sys_call6(SYS_FCNTL, (UINT64)(long)fd, (UINT64)(long)cmd, (UINT64)(long)arg, 0, 0, 0);
}

static inline long sys_dup2(int fd, int dst) {
    return sys_call6(SYS_DUP2, (UINT64)(long)fd, (UINT64)(long)dst, 0, 0, 0, 0);
}

static inline long sys_getppid(void) {
    return sys_call6(SYS_GETPPID, 0, 0, 0, 0, 0, 0);
}

static inline long sys_fstat(int fd, SysStat* out) {
    return sys_call6(SYS_FSTAT, (UINT64)(long)fd, (UINT64)out, 0, 0, 0, 0);
}

static inline long sys_mkdir(const char* path) {
    return sys_call6(SYS_MKDIR, (UINT64)(unsigned long)path, 0, 0, 0, 0, 0);
}

static inline long sys_unlink(const char* path) {
    return sys_call6(SYS_UNLINK, (UINT64)(unsigned long)path, 0, 0, 0, 0, 0);
}

static inline long sys_yield(void) {
    return sys_call6(SYS_YIELD, 0, 0, 0, 0, 0, 0);
}

static inline long sys_sleep_ms(UINT64 ms) {
    return sys_call6(SYS_SLEEP_MS, ms, 0, 0, 0, 0, 0);
}

static inline long sys_getpid(void) {
    return sys_call6(SYS_GETPID, 0, 0, 0, 0, 0, 0);
}

static inline long sys_uptime_ms(void) {
    return sys_call6(SYS_UPTIME_MS, 0, 0, 0, 0, 0, 0);
}

static inline UINT64 u_strlen(const char* s) {
    UINT64 n = 0ULL;
    while (s[n] != '\0') n++;
    return n;
}

static inline int u_write_all(int fd, const char* data, UINT64 len) {
    while (len) {
        long n = sys_write(fd, data, len);
        if (n <= 0) return n < 0 ? (int)n : SYS_ERR_INVAL;
        data += n;
        len -= (UINT64)n;
    }
    return 0;
}

static inline int u_puts(const char* s) {
    return u_write_all(SYS_FD_STDOUT, s, u_strlen(s));
}

static inline int u_put_u64(UINT64 v) {
    char buf[24];
    UINT32 i = 0U;
    if (v == 0ULL) {
        buf[i++] = '0';
    } else {
        char tmp[24];
        UINT32 t = 0U;
        while (v > 0ULL) {
            tmp[t++] = (char)('0' + (v % 10ULL));
            v /= 10ULL;
        }
        while (t > 0U) {
            buf[i++] = tmp[--t];
        }
    }
    return u_write_all(SYS_FD_STDOUT, buf, (UINT64)i);
}

static inline long sys_chdir(const char* path) {
    return sys_call6(SYS_CHDIR, (UINT64)path, 0, 0, 0, 0, 0);
}

static inline long sys_getcwd(char* buf, UINT64 capacity) {
    return sys_call6(SYS_GETCWD, (UINT64)buf, capacity, 0, 0, 0, 0);
}

static inline long sys_rename(const char* from, const char* to) {
    return sys_call6(SYS_RENAME, (UINT64)from, (UINT64)to, 0, 0, 0, 0);
}

static inline long sys_env_get(UINT32 index, SysEnvVar* var) {
    return sys_call6(SYS_ENV_GET, index, (UINT64)var, 0, 0, 0, 0);
}

static inline long sys_env_set(const char* name, const char* value) {
    return sys_call6(SYS_ENV_SET, (UINT64)name, (UINT64)value, 0, 0, 0, 0);
}

static inline long sys_kill(int pid) {
    return sys_call6(SYS_KILL, (UINT64)pid, 0, 0, 0, 0, 0);
}

static inline long sys_spawn_flags(const char* path, const char* const* argv, UINT32 flags) {
    return sys_call6(SYS_SPAWN, (UINT64)path, (UINT64)argv, flags, 0, 0, 0);
}

static inline long sys_spawn(const char* path, const char* const* argv) {
    return sys_spawn_flags(path, argv, 0);
}

static inline long sys_wait_flags(int pid, int* out_code, UINT32 flags) {
    return sys_call6(SYS_WAIT, (UINT64)pid, (UINT64)out_code, flags, 0, 0, 0);
}

static inline long sys_wait(int pid, int* out_code) {
    return sys_wait_flags(pid, out_code, 0);
}

static inline long sys_readdir(int fd, SysDirent* out) {
    return sys_call6(SYS_READDIR,
                     (UINT64)(long)fd,
                     (UINT64)(unsigned long)out,
                     0, 0, 0, 0);
}

static inline int u_strcmp(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

#endif
