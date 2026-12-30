#include <jos/hard_float.h>

#if JOS_HARD_FLOAT
#include <float.h>

_Static_assert(FLT_RADIX == 2 && FLT_MANT_DIG == 24 && DBL_MANT_DIG == 53 &&
               sizeof(float) == 4 && sizeof(double) == 8,
               "jOS requires binary32 and binary64");

#if defined(__x86_64__) && defined(__SSE2__) && !defined(__AVX__)
#define SQRT32 "sqrtss %1, %0"
#define SQRT64 "sqrtsd %1, %0"
#define FP_REG "x"
#elif defined(__aarch64__) && (__ARM_FP & 8)
#define SQRT32 "fsqrt %s0, %s1"
#define SQRT64 "fsqrt %d0, %d1"
#define FP_REG "w"
#elif defined(__riscv) && __riscv_flen == 32 && defined(__riscv_float_abi_single)
#define SQRT32 "fsqrt.s %0, %1, dyn"
#define FP_REG "f"
#elif defined(__riscv) && __riscv_flen == 64 && defined(__riscv_float_abi_double)
#define SQRT32 "fsqrt.s %0, %1, dyn"
#define SQRT64 "fsqrt.d %0, %1, dyn"
#define FP_REG "f"
#else
#error "Unsupported jOS hard-float ABI. Check user/arch.mk."
#endif

float jos_sqrtf_hw(float x) {
    float result;
    __asm__ volatile(SQRT32 : "=" FP_REG(result) : FP_REG(x) : "memory");
    return result;
}

#ifdef SQRT64
double jos_sqrt_hw(double x) {
    double result;
    __asm__ volatile(SQRT64 : "=" FP_REG(result) : FP_REG(x) : "memory");
    return result;
}
#endif
#endif
