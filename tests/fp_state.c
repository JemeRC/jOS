// Run the kernel's unprivileged FP context instructions on the host CPU.
// No interrupt handler, page-table operation or fake trap is involved.
#include <sched/task.h>
#include <fenv.h>
#include <float.h>
#include <jos/hard_float.h>

static void save(ArchFpuState* image, UINT64 value) {
#if defined(__x86_64__)
    __asm__ volatile("movq %0, %%xmm15" :: "r"(value) : "xmm15", "memory");
#elif defined(__aarch64__)
    __asm__ volatile("fmov d31, %0" :: "r"(value) : "v31", "memory");
#elif defined(__riscv)
    __asm__ volatile("fmv.d.x ft11, %0" :: "r"(value) : "ft11", "memory");
#endif
    arch_fpu_save(image);
}

static UINT64 restore(const ArchFpuState* image) {
    UINT64 value;
    arch_fpu_restore(image);
#if defined(__x86_64__)
    __asm__ volatile("movq %%xmm15, %0" : "=r"(value) :: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("fmov %0, d31" : "=r"(value) :: "memory");
#elif defined(__riscv)
    __asm__ volatile("fmv.x.d %0, ft11" : "=r"(value) :: "memory");
#endif
    return value;
}

static int exercise(void) {
    ArchFpuState up, down;
    UINT64 a = 0x4010000012345678ULL, b = 0x40000000abcdef01ULL;
    if (fesetenv(FE_DFL_ENV) || fesetround(FE_UPWARD) || feraiseexcept(FE_INVALID))
        return 1;
    save(&up, a);
    if (fesetenv(FE_DFL_ENV) || fesetround(FE_DOWNWARD) || feraiseexcept(FE_DIVBYZERO))
        return 2;
    save(&down, b);
    for (unsigned i = 0; i < 4096; ++i) {
        if (restore(&up) != a || FLT_ROUNDS != 2 || fetestexcept(FE_ALL_EXCEPT) != FE_INVALID)
            return 3;
        volatile double hi = jos_sqrt_hw(2.0);
        if (restore(&down) != b || FLT_ROUNDS != 3 || fetestexcept(FE_ALL_EXCEPT) != FE_DIVBYZERO)
            return 4;
        if (!(jos_sqrt_hw(2.0) < hi)) return 5;
    }
    return 0;
}

int main(void) {
    ArchFpuState original;
    arch_fpu_save(&original);
    int status = exercise();
    arch_fpu_restore(&original);
    return status;
}
