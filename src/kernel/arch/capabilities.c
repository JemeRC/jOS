#include <arch/capabilities.h>
#include <lib/kprintf.h>

CpuCaps cpu_caps;

CpuCaps cpu_riscv64(UINT64 misa) {
    // MISA can legally read as zero. Never probe F/D by executing an instruction.
    int f = (misa >> 5) & 1;
    int d = f && (misa & (1ULL << 3));
    return (CpuCaps){ .arch = "riscv64", .fp32 = f, .fp64 = d,
        .atomics = misa & 1, .vector = (misa >> 21) & 1,
        .fp = d ? CPU_FP_DOUBLE : f ? CPU_FP_SINGLE : CPU_FP_NONE };
}

CpuCaps cpu_x86_64(UINT32 ecx, UINT32 edx) {
    // The FXSAVE backend requires x87, FXSR, SSE and SSE2.
    const UINT32 required = 1U | (7U << 24);
    int ok = (edx & required) == required;
    return (CpuCaps){ .arch = "x86_64", .fp32 = ok, .fp64 = ok, .atomics = 1,
        .simd = (edx >> 26) & 1, .avx = (ecx >> 28) & 1,
        .fp = ok ? CPU_FP_DOUBLE : CPU_FP_NONE };
}

CpuCaps cpu_aarch64(UINT64 pfr0, UINT64 isar0) {
    unsigned fp = (pfr0 >> 16) & 15, simd = (pfr0 >> 20) & 15;
    int has_fp = fp <= 1, has_simd = simd <= 1;
    unsigned atomic = (isar0 >> 20) & 15;
    return (CpuCaps){ .arch = "aarch64", .fp32 = has_fp, .fp64 = has_fp,
        .simd = has_simd, .atomics = 1, .lse = atomic == 2 || atomic == 3,
        .fp = has_fp && has_simd ? CPU_FP_DOUBLE : CPU_FP_NONE };
}

CpuFp cpu_select_fp(CpuFp available, CpuFp maximum) {
    return available < maximum ? available : maximum;
}

const char* cpu_profile(CpuFp mode) {
    return mode == CPU_FP_DOUBLE ? "hard" : mode == CPU_FP_SINGLE ? "single" : "soft";
}

int cpu_riscv_abi_ok(CpuFp fp, UINT32 flags) {
    // EF_RISCV_FLOAT_ABI encodes soft, single, double and quad, in that order.
    // RVE and quad are unsupported. The ABI alone cannot certify the whole ISA.
    return !(flags & 8U) && ((flags >> 1) & 3U) <= (unsigned)fp;
}

size_t cpu_snapshot(char* buf, size_t capacity) {
    const CpuCaps* c = &cpu_caps;
    return kformat(buf, capacity,
        "Architecture: %s\nHardware: fp32=%u fp64=%u atomics=%u simd=%u avx=%u lse=%u rvv=%u\n"
        "FP context: %s\nUser FP: %s\n", c->arch, (unsigned)c->fp32, (unsigned)c->fp64,
        (unsigned)c->atomics, (unsigned)c->simd, (unsigned)c->avx, (unsigned)c->lse,
        (unsigned)c->vector, c->fp == CPU_FP_DOUBLE ? "double" :
        c->fp == CPU_FP_SINGLE ? "single" : "off", cpu_profile(c->user_fp));
}
