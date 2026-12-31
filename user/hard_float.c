// Linked into /bin/hello. Two separate address spaces exercise the actual
// scheduler, with a different rounding direction and exception in each.
#include "jos_user.h"

#include <fenv.h>
#include <float.h>
#include <jos/fp.h>
#include <math.h>
#include <sys/wait.h>

// Hold a bit pattern in a caller-saved FP register across the sleep trap.
// No spill to the stack can hide a broken context switch.
static int sleep_with_register(UINT64 cookie) {
#if !JOS_HARD_FLOAT || defined(JOS_SYSCALL_DISPATCH)
    // A software environment has no FP registers. Hosted calls may clobber them.
    (void)cookie;
    return sys_sleep_ms(1) == 0;
#else
    UINT64 seen;
#if defined(__x86_64__)
    long rc = SYS_SLEEP_MS;
    __asm__ volatile("movq %2, %%xmm15\n\tint $0x80\n\tmovq %%xmm15, %0"
                     : "=r"(seen), "+a"(rc) : "r"(cookie), "D"(1UL)
                     : "xmm15", "cc", "memory");
#elif defined(__aarch64__)
    register long rc __asm__("x0") = 1;
    register long nr __asm__("x8") = SYS_SLEEP_MS;
    __asm__ volatile("fmov d31, %2\n\tsvc #0\n\tfmov %0, d31"
                     : "=r"(seen), "+r"(rc) : "r"(cookie), "r"(nr)
                     : "v31", "cc", "memory");
#elif defined(__riscv)
    register long rc __asm__("a0") = 1;
    register long nr __asm__("a7") = SYS_SLEEP_MS;
#if __riscv_flen == 32
    cookie = ((cookie >> 32) + (UINT32)cookie) & 0x7fffffffU;
    __asm__ volatile("fmv.w.x ft11, %2\n\tecall\n\tfmv.x.w %0, ft11"
#else
    __asm__ volatile("fmv.d.x ft11, %2\n\tecall\n\tfmv.x.d %0, ft11"
#endif
                     : "=r"(seen), "+r"(rc) : "r"(cookie), "r"(nr)
                     : "ft11", "memory");
#endif
    return rc == 0 && seen == cookie;
#endif
}

int fp_smoke(int child) {
    if (fegetround() != FE_TONEAREST || fetestexcept(FE_ALL_EXCEPT)) return 50;
#if JOS_HARD_FLOAT || defined(__riscv)
    if (jos_sqrtf(6.25f) != 2.5f || jos_sqrt(2.25) != 1.5) return 51;
    if (fetestexcept(FE_ALL_EXCEPT)) return 61;
    // Exercise public math.h calls through the same freestanding archive
    // and ABI as the shell, without changing the exception state below.
    if (sqrt(2.25) != 1.5 || hypot(3.0, 4.0) != 5.0) return 60;
    if (fetestexcept(FE_ALL_EXCEPT)) return 62;
    if (round(-0.5) != -1.0 || pow(-3.0, 5.0) != -243.0) return 60;
    if (fetestexcept(FE_ALL_EXCEPT)) return 63;
#else
    if (jos_sqrt32(0x40c80000) != 0x40200000 ||
        jos_sqrt64(0x4002000000000000ULL) != 0x3ff8000000000000ULL) return 51;
#endif
    int mode = child ? FE_UPWARD : FE_DOWNWARD;
    int flag = child ? FE_INVALID : FE_DIVBYZERO;
    if (fesetround(mode) || feraiseexcept(flag)) return 52;
    // Confirm the starting state before attributing any change to a switch.
    if (fegetround() != mode || FLT_ROUNDS != (child ? 2 : 3) ||
        fetestexcept(FE_ALL_EXCEPT) != flag) return 64;
    long pid = 0;
    if (!child) {
        const char* args[] = { "hello", "--fp-child", 0 };
        pid = sys_spawn("/bin/hello", args);
        if (pid < 2) return 53;
    }
    for (UINT64 i = 0; i < 4; ++i) {
        if (!sleep_with_register((child ? 0x4010000000000000ULL : 0x4000000000000000ULL) + i))
            return 54;
        if (fegetround() != mode || FLT_ROUNDS != (child ? 2 : 3) ||
            fetestexcept(FE_ALL_EXCEPT) != flag) return 55;
    }
    // Halfway between 1 and its next representable double.
#if JOS_HARD_FLOAT || defined(__riscv)
    volatile double one = 1.0, half = DBL_EPSILON / 2.0;
    volatile double rounded = one + half;
    if (rounded != (child ? 1.0 + DBL_EPSILON : 1.0)) return 56;
#else
    if (jos_add64(0x3ff0000000000000ULL, 0x3ca0000000000000ULL) !=
        0x3ff0000000000000ULL + (unsigned)child) return 56;
#endif
    if (child) return 0;
    int status;
    if (waitpid((pid_t)pid, &status, 0) != pid || !WIFEXITED(status)) return 57;
    if (WEXITSTATUS(status)) return WEXITSTATUS(status);
    if (fegetround() != mode || fetestexcept(FE_INVALID | FE_DIVBYZERO) != flag)
        return 58;
    if (fesetenv(FE_DFL_ENV)) return 59;
#if !JOS_HARD_FLOAT
    u_puts("[OK] Soft-float process isolation passed\n");
#elif defined(__riscv) && __riscv_flen == 32
    u_puts("[OK] Mixed-float process isolation passed\n");
#else
    u_puts("[OK] Hard-float process isolation passed\n");
#endif
    return 0;
}
