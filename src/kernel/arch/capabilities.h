#ifndef JOS_CPU_CAPABILITIES_H
#define JOS_CPU_CAPABILITIES_H

#include <bootinfo.h>
#include <stddef.h>

typedef enum { CPU_FP_NONE, CPU_FP_SINGLE, CPU_FP_DOUBLE } CpuFp;
typedef struct {
    const char* arch;
    CpuFp fp;              // Widest usable context after CPU initialization
    CpuFp user_fp;         // Highest compatible embedded program set
    int fp32, fp64;        // Hardware support
    int simd, atomics;
    int avx, lse, vector;  // Report only. No AVX, SVE or V context switching.
} CpuCaps;

// jOS currently runs on the boot CPU only.
extern CpuCaps cpu_caps;
CpuCaps cpu_riscv64(UINT64 misa);
CpuCaps cpu_x86_64(UINT32 ecx, UINT32 edx);
CpuCaps cpu_aarch64(UINT64 pfr0, UINT64 isar0);
CpuFp cpu_select_fp(CpuFp available, CpuFp maximum);
const char* cpu_profile(CpuFp mode);
int cpu_riscv_abi_ok(CpuFp fp, UINT32 flags);
size_t cpu_snapshot(char* buf, size_t capacity);

#endif
