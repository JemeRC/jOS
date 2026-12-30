#ifndef JOS_JLIBC_FP_H
#define JOS_JLIBC_FP_H

#include <jos/hard_float.h>
#include <jos/soft_float.h>

// Raw operations for math.h implementations. Public errno policy belongs to libm.
// The RV64 LP64 ABI supports native C floating types using integer registers.
#if JOS_HARD_FLOAT || defined(__riscv)
static inline float jos_sqrtf(float x) {
#if JOS_HARD_FLOAT
    return jos_sqrtf_hw(x);
#else
    union { float value; uint32_t bits; } u = {x};
    u.bits = jos_sqrt32(u.bits);
    return u.value;
#endif
}
static inline double jos_sqrt(double x) {
#if JOS_HARD_FLOAT && (!defined(__riscv) || __riscv_flen >= 64)
    return jos_sqrt_hw(x);
#else
    union { double value; uint64_t bits; } u = {x};
    u.bits = jos_sqrt64(u.bits);
    return u.value;
#endif
}
#endif
#endif
