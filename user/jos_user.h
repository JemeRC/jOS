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
    register UINT64 r10 __asm__("r10") = a3;
    register UINT64 r8  __asm__("r8")  = a4;
    register UINT64 r9  __asm__("r9")  = a5;
    __asm__ __volatile__(
        "int $0x80"
        : "+a"(num)
        : "D"(a0), "S"(a1), "d"(a2), "r"(r10), "r"(r8), "r"(r9)
        : "memory"
    );
    return (long)num;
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
#elif defined(__riscv)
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
#else
#error "Unsupported architecture for jOS syscalls"
#endif
}
#endif

static inline UINT64 sys_ptr(const void* ptr) {
    return (UINT64)(unsigned long)ptr;
}

// ==============================================================================
// jOS-specific syscalls (still used directly by user/ alongside jLibC)
// ==============================================================================
static inline long sys_uptime_ms(void) {
    return sys_call6(SYS_UPTIME_MS, 0, 0, 0, 0, 0, 0);
}

static inline long sys_sleep_ms(UINT64 ms) {
    return sys_call6(SYS_SLEEP_MS, ms, 0, 0, 0, 0, 0);
}

static inline long sys_yield(void) {
    return sys_call6(SYS_YIELD, 0, 0, 0, 0, 0, 0);
}

static inline long sys_env_get(UINT32 index, SysEnvVar* var) {
    return sys_call6(SYS_ENV_GET, (UINT64)index, sys_ptr(var), 0, 0, 0, 0);
}

static inline long sys_env_set(const char* name, const char* value) {
    return sys_call6(SYS_ENV_SET, sys_ptr(name), sys_ptr(value), 0, 0, 0, 0);
}

static inline long sys_kill(int pid) {
    return sys_call6(SYS_KILL, (UINT64)(long)pid, 0, 0, 0, 0, 0);
}

static inline long sys_spawn_flags(const char* path, const char* const* argv, UINT32 flags) {
    return sys_call6(SYS_SPAWN, sys_ptr(path), sys_ptr(argv), (UINT64)flags, 0, 0, 0);
}

// ==============================================================================
// POSIX-mapped syscalls (kept for jLibC and JOS_SYSCALL_DISPATCH host tests)
// ==============================================================================
__attribute__((noreturn))
static inline void sys_exit(int code) {
    sys_call6(SYS_EXIT, (UINT64)(long)code, 0, 0, 0, 0, 0);
    for (;;) {}
}

static inline long sys_write(int fd, const void* buf, UINT64 len) {
    return sys_call6(SYS_WRITE, (UINT64)(long)fd, sys_ptr(buf), len, 0, 0, 0);
}

static inline long sys_read(int fd, void* buf, UINT64 len) {
    return sys_call6(SYS_READ, (UINT64)(long)fd, sys_ptr(buf), len, 0, 0, 0);
}

static inline long sys_open(const char* path, UINT32 flags) {
    return sys_call6(SYS_OPEN, sys_ptr(path), (UINT64)flags, 0, 0, 0, 0);
}

static inline long sys_close(int fd) {
    return sys_call6(SYS_CLOSE, (UINT64)(long)fd, 0, 0, 0, 0, 0);
}

static inline long sys_seek(int fd, long offset, int whence) {
    return sys_call6(SYS_SEEK, (UINT64)(long)fd, (UINT64)offset, (UINT64)(long)whence, 0, 0, 0);
}

static inline long sys_ftruncate(int fd, long length) {
    return sys_call6(SYS_FTRUNCATE, (UINT64)(long)fd, (UINT64)length, 0, 0, 0, 0);
}

static inline long sys_stat(const char* path, SysStat* out) {
    return sys_call6(SYS_STAT, sys_ptr(path), sys_ptr(out), 0, 0, 0, 0);
}

static inline long sys_fstat(int fd, SysStat* out) {
    return sys_call6(SYS_FSTAT, (UINT64)(long)fd, sys_ptr(out), 0, 0, 0, 0);
}

static inline long sys_mkdir(const char* path) {
    return sys_call6(SYS_MKDIR, sys_ptr(path), 0, 0, 0, 0, 0);
}

static inline long sys_unlink(const char* path) {
    return sys_call6(SYS_UNLINK, sys_ptr(path), 0, 0, 0, 0, 0);
}

static inline long sys_rename(const char* from, const char* to) {
    return sys_call6(SYS_RENAME, sys_ptr(from), sys_ptr(to), 0, 0, 0, 0);
}

static inline long sys_readdir(int fd, SysDirent* out) {
    return sys_call6(SYS_READDIR, (UINT64)(long)fd, sys_ptr(out), 0, 0, 0, 0);
}

static inline long sys_chdir(const char* path) {
    return sys_call6(SYS_CHDIR, sys_ptr(path), 0, 0, 0, 0, 0);
}

static inline long sys_getcwd(char* buf, UINT64 capacity) {
    return sys_call6(SYS_GETCWD, sys_ptr(buf), capacity, 0, 0, 0, 0);
}

static inline long sys_brk(UINT64 address) {
    return sys_call6(SYS_BRK, address, 0, 0, 0, 0, 0);
}

static inline long sys_pipe(int fds[2]) {
    return sys_call6(SYS_PIPE, sys_ptr(fds), 0, 0, 0, 0, 0);
}

static inline long sys_fcntl(int fd, int cmd, int arg) {
    return sys_call6(SYS_FCNTL, (UINT64)(long)fd, (UINT64)(long)cmd, (UINT64)(long)arg, 0, 0, 0);
}

static inline long sys_dup2(int fd, int dst) {
    return sys_call6(SYS_DUP2, (UINT64)(long)fd, (UINT64)(long)dst, 0, 0, 0, 0);
}

static inline long sys_getpid(void) {
    return sys_call6(SYS_GETPID, 0, 0, 0, 0, 0, 0);
}

static inline long sys_getppid(void) {
    return sys_call6(SYS_GETPPID, 0, 0, 0, 0, 0, 0);
}

static inline long sys_wait_flags(int pid, int* out_code, UINT32 flags) {
    return sys_call6(SYS_WAIT, (UINT64)(long)pid, sys_ptr(out_code), (UINT64)flags, 0, 0, 0);
}

// ==============================================================================
// Convenience wrappers (used by jLibC/src/stdlib/process.c and spawn/spawn.c)
// ==============================================================================
static inline long sys_spawn(const char* path, const char* const* argv) {
    return sys_spawn_flags(path, argv, 0);
}

static inline long sys_wait(int pid, int* out_code) {
    return sys_wait_flags(pid, out_code, 0);
}

#endif