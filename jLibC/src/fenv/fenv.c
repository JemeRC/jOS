// File: ./jLibC/src/fenv/fenv.c
// ==============================================================================
// jLibC Floating-Point Environment Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// ==============================================================================

#include <fenv.h>
#include <float.h>
#include <stddef.h>

// ==============================================================================
// Integer-only user build
// ==============================================================================
#if defined(JOS_HARD_FLOAT) && !JOS_HARD_FLOAT
// User processes have private data segments. Move this to TLS with user threads.
static fenv_t environment;

int feclearexcept(int excepts) {
    environment.flags &= ~(excepts & FE_ALL_EXCEPT);
    return 0;
}
int fetestexcept(int excepts) { return environment.flags & excepts & FE_ALL_EXCEPT; }
int feraiseexcept(int excepts) {
    environment.flags |= excepts & FE_ALL_EXCEPT;
    return 0;
}
int fegetexceptflag(fexcept_t* flagp, int excepts) {
    if (!flagp) return -1;
    *flagp = (fexcept_t)fetestexcept(excepts);
    return 0;
}
int fesetexceptflag(const fexcept_t* flagp, int excepts) {
    if (!flagp) return -1;
    feclearexcept(excepts);
    return feraiseexcept((int)*flagp & excepts);
}
int fegetround(void) { return environment.round; }
int fesetround(int round) {
    if (round != FE_TONEAREST && round != FE_UPWARD &&
        round != FE_DOWNWARD && round != FE_TOWARDZERO) return -1;
    environment.round = round;
    return 0;
}
int fegetenv(fenv_t* envp) {
    if (!envp) return -1;
    *envp = environment;
    return 0;
}
int feholdexcept(fenv_t* envp) {
    if (fegetenv(envp)) return -1;
    return feclearexcept(FE_ALL_EXCEPT);
}
int fesetenv(const fenv_t* envp) {
    if (!envp) return -1;
    environment = envp == FE_DFL_ENV ? (fenv_t){0, FE_TONEAREST} : *envp;
    return 0;
}
int feupdateenv(const fenv_t* envp) {
    int flags = environment.flags;
    if (fesetenv(envp)) return -1;
    return feraiseexcept(flags);
}

#elif defined(__x86_64__)
// x87 FPU + SSE MXCSR

#define X87_CW_DEFAULT  0x037FU  // All masked, 64-bit precision, round nearest.
#define X87_CW_MASK_ALL 0x003FU
#define X87_CW_RMASK    0x0C00U
#define MXCSR_MASK_ALL  0x1F80U
#define MXCSR_FLAG_MASK 0x003FU
#define MXCSR_RMASK     0x6000U

static inline uint32_t x86_stmxcsr(void) {
    uint32_t mxcsr = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(mxcsr) :: "memory");
    return mxcsr;
}

static inline void x86_ldmxcsr(uint32_t mxcsr) {
    __asm__ volatile("ldmxcsr %0" :: "m"(mxcsr) : "memory");
}

static inline uint16_t x86_fnstsw(void) {
    uint16_t sw = 0U;
    __asm__ volatile("fnstsw %0" : "=a"(sw) :: "memory");
    return sw;
}

static inline uint16_t x86_fnstcw(void) {
    uint16_t cw = 0U;
    __asm__ volatile("fnstcw %0" : "=m"(cw) :: "memory");
    return cw;
}

static inline void x86_fldcw(uint16_t cw) {
    __asm__ volatile("fldcw %0" :: "m"(cw) : "memory");
}

static inline void x86_fnstenv(unsigned char buf[28]) {
    __asm__ volatile("fnstenv (%0)" :: "r"(buf) : "memory");
}

static inline void x86_fldenv(const unsigned char buf[28]) {
    __asm__ volatile("fldenv (%0)" :: "r"(buf) : "memory");
}

static inline void x86_fnclex(void) {
    __asm__ volatile("fnclex" ::: "memory");
}

int feclearexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    if (mask == 0U) {
        return 0;
    }

    unsigned char x87[28];
    x86_fnstenv(x87);
    x87[4] = (unsigned char)(x87[4] & (unsigned char)~mask);
    x86_fldenv(x87);

    uint32_t mxcsr = x86_stmxcsr();
    mxcsr &= ~mask;
    x86_ldmxcsr(mxcsr);
    return 0;
}

int fetestexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    uint32_t active = (uint32_t)x86_fnstsw() | x86_stmxcsr();
    return (int)(active & mask);
}

int feraiseexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    if (mask == 0U) {
        return 0;
    }

    uint32_t mxcsr = x86_stmxcsr();
    mxcsr |= mask;
    x86_ldmxcsr(mxcsr);
    return 0;
}

int fegetexceptflag(fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    *flagp = (fexcept_t)fetestexcept(excepts);
    return 0;
}

int fesetexceptflag(const fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    uint32_t want = (uint32_t)*flagp & mask;

    (void)feclearexcept((int)mask);
    if (want != 0U) {
        uint32_t mxcsr = x86_stmxcsr();
        mxcsr |= want;
        x86_ldmxcsr(mxcsr);
    }
    return 0;
}

int fegetround(void) {
    return (int)((x86_stmxcsr() & MXCSR_RMASK) >> 3);
}

int fesetround(int round) {
    if (((unsigned int)round & ~X87_CW_RMASK) != 0U) {
        return -1;
    }

    uint16_t cw = x86_fnstcw();
    cw = (uint16_t)((cw & ~X87_CW_RMASK) | (uint16_t)round);
    x86_fldcw(cw);

    uint32_t mxcsr = x86_stmxcsr();
    mxcsr = (mxcsr & ~MXCSR_RMASK) | ((uint32_t)round << 3);
    x86_ldmxcsr(mxcsr);
    return 0;
}

int fegetenv(fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    // fnstenv masks all x87 exceptions; reload immediately to preserve masks.
    x86_fnstenv(envp->__x87);
    x86_fldenv(envp->__x87);
    envp->__mxcsr = x86_stmxcsr();
    return 0;
}

int feholdexcept(fenv_t* envp) {
    if (fegetenv(envp) != 0) {
        return -1;
    }
    x86_fnclex();

    uint16_t cw = x86_fnstcw();
    cw = (uint16_t)(cw | X87_CW_MASK_ALL);
    x86_fldcw(cw);

    uint32_t mxcsr = x86_stmxcsr();
    mxcsr = (mxcsr & ~MXCSR_FLAG_MASK) | MXCSR_MASK_ALL;
    x86_ldmxcsr(mxcsr);
    return 0;
}

int fesetenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    if (envp == FE_DFL_ENV) {
        unsigned char x87[28];
        x86_fnstenv(x87);
        x87[0] = (unsigned char)(X87_CW_DEFAULT & 0xFFU);
        x87[1] = (unsigned char)(X87_CW_DEFAULT >> 8);
        x87[4] = 0U;
        x87[5] = 0U;
        x86_fldenv(x87);
        x86_ldmxcsr(MXCSR_MASK_ALL);
        return 0;
    }
    x86_fldenv(envp->__x87);
    x86_ldmxcsr(envp->__mxcsr);
    return 0;
}

int feupdateenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    int raised = fetestexcept(FE_ALL_EXCEPT);
    if (fesetenv(envp) != 0) {
        return -1;
    }
    return feraiseexcept(raised);
}

// ==============================================================================
// AArch64 (FPCR / FPSR)
// ==============================================================================
#elif defined(__aarch64__)

#define A64_FPCR_RMASK    0x00C00000ULL
#define A64_FPCR_TRAPMASK 0x00009F00ULL // IDE and the five IEEE trap enables
#define A64_FPSR_IDC      0x80ULL

static inline uint64_t a64_get_fpcr(void) {
    uint64_t v = 0ULL;
    __asm__ volatile("mrs %0, fpcr" : "=r"(v) :: "memory");
    return v;
}

static inline void a64_set_fpcr(uint64_t v) {
    __asm__ volatile("msr fpcr, %0" :: "r"(v) : "memory");
}

static inline uint64_t a64_get_fpsr(void) {
    uint64_t v = 0ULL;
    __asm__ volatile("mrs %0, fpsr" : "=r"(v) :: "memory");
    return v;
}

static inline void a64_set_fpsr(uint64_t v) {
    __asm__ volatile("msr fpsr, %0" :: "r"(v) : "memory");
}

int feclearexcept(int excepts) {
    uint64_t mask = (uint64_t)(excepts & FE_ALL_EXCEPT);
    a64_set_fpsr(a64_get_fpsr() & ~mask);
    return 0;
}

int fetestexcept(int excepts) {
    uint64_t mask = (uint64_t)(excepts & FE_ALL_EXCEPT);
    return (int)(a64_get_fpsr() & mask);
}

int feraiseexcept(int excepts) {
    uint64_t mask = (uint64_t)(excepts & FE_ALL_EXCEPT);
    a64_set_fpsr(a64_get_fpsr() | mask);
    return 0;
}

int fegetexceptflag(fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    *flagp = (fexcept_t)fetestexcept(excepts);
    return 0;
}

int fesetexceptflag(const fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    uint64_t mask = (uint64_t)(excepts & FE_ALL_EXCEPT);
    uint64_t fpsr = a64_get_fpsr();
    fpsr = (fpsr & ~mask) | ((uint64_t)*flagp & mask);
    a64_set_fpsr(fpsr);
    return 0;
}

int fegetround(void) {
    return (int)(a64_get_fpcr() & A64_FPCR_RMASK);
}

int fesetround(int round) {
    if (((uint64_t)(unsigned int)round & ~A64_FPCR_RMASK) != 0ULL) {
        return -1;
    }
    uint64_t fpcr = a64_get_fpcr();
    fpcr = (fpcr & ~A64_FPCR_RMASK) | (uint64_t)(unsigned int)round;
    a64_set_fpcr(fpcr);
    return 0;
}

int fegetenv(fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    envp->__fpcr = a64_get_fpcr();
    envp->__fpsr = a64_get_fpsr();
    return 0;
}

int feholdexcept(fenv_t* envp) {
    if (fegetenv(envp) != 0) {
        return -1;
    }
    a64_set_fpcr(envp->__fpcr & ~A64_FPCR_TRAPMASK);
    a64_set_fpsr(envp->__fpsr & ~(uint64_t)(FE_ALL_EXCEPT | A64_FPSR_IDC));
    return 0;
}

int fesetenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    if (envp == FE_DFL_ENV) {
        a64_set_fpcr(0ULL);
        a64_set_fpsr(0ULL);
        return 0;
    }
    a64_set_fpcr(envp->__fpcr);
    a64_set_fpsr(envp->__fpsr);
    return 0;
}

int feupdateenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    int raised = fetestexcept(FE_ALL_EXCEPT);
    if (fesetenv(envp) != 0) {
        return -1;
    }
    return feraiseexcept(raised);
}

// ==============================================================================
// RISC-V 64 (fcsr / frm / fflags)
// ==============================================================================
#elif defined(__riscv) && (__riscv_xlen == 64)

static inline uint32_t rv_frflags(void) {
    uint32_t v = 0U;
    __asm__ volatile("frflags %0" : "=r"(v) :: "memory");
    return v;
}

static inline void rv_fsflags(uint32_t v) {
    __asm__ volatile("fsflags %0" :: "r"(v) : "memory");
}

static inline uint32_t rv_frrm(void) {
    uint32_t v = 0U;
    __asm__ volatile("frrm %0" : "=r"(v) :: "memory");
    return v;
}

static inline void rv_fsrm(uint32_t v) {
    __asm__ volatile("fsrm %0" :: "r"(v) : "memory");
}

static inline uint32_t rv_frcsr(void) {
    uint32_t v = 0U;
    __asm__ volatile("frcsr %0" : "=r"(v) :: "memory");
    return v;
}

static inline void rv_fscsr(uint32_t v) {
    __asm__ volatile("fscsr %0" :: "r"(v) : "memory");
}

int feclearexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    rv_fsflags(rv_frflags() & ~mask);
    return 0;
}

int fetestexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    return (int)(rv_frflags() & mask);
}

int feraiseexcept(int excepts) {
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    rv_fsflags(rv_frflags() | mask);
    return 0;
}

int fegetexceptflag(fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    *flagp = (fexcept_t)fetestexcept(excepts);
    return 0;
}

int fesetexceptflag(const fexcept_t* flagp, int excepts) {
    if (flagp == NULL) {
        return -1;
    }
    uint32_t mask = (uint32_t)(excepts & FE_ALL_EXCEPT);
    uint32_t flags = rv_frflags();
    flags = (flags & ~mask) | ((uint32_t)*flagp & mask);
    rv_fsflags(flags);
    return 0;
}

int fegetround(void) {
    return (int)rv_frrm();
}

int fesetround(int round) {
    if ((unsigned int)round > 3U) {
        return -1;
    }
    rv_fsrm((uint32_t)round);
    return 0;
}

int fegetenv(fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    *envp = rv_frcsr();
    return 0;
}

int feholdexcept(fenv_t* envp) {
    if (fegetenv(envp) != 0) {
        return -1;
    }
    rv_fsflags(0U);
    return 0;
}

int fesetenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    if (envp == FE_DFL_ENV) {
        rv_fscsr(0U);
        return 0;
    }
    rv_fscsr(*envp);
    return 0;
}

int feupdateenv(const fenv_t* envp) {
    if (envp == NULL) {
        return -1;
    }
    int raised = fetestexcept(FE_ALL_EXCEPT);
    if (fesetenv(envp) != 0) {
        return -1;
    }
    return feraiseexcept(raised);
}

#else
    #error "jLibC <fenv.h>: unsupported target architecture"
#endif

int __jlibc_flt_rounds(void) {
    switch (fegetround()) {
        case FE_TOWARDZERO: return 0;
        case FE_TONEAREST:  return 1;
        case FE_UPWARD:     return 2;
        case FE_DOWNWARD:   return 3;
        default:            return -1;
    }
}
