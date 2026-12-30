#include <assert.h>
#include <arch/capabilities.h>

int main(void) {
    const unsigned f = 1U << 5, d = 1U << 3;
    assert(cpu_riscv64(0).fp == CPU_FP_NONE);
    assert(cpu_riscv64(d).fp == CPU_FP_NONE);
    assert(cpu_riscv64(f).fp == CPU_FP_SINGLE);
    CpuCaps rv = cpu_riscv64(f | d | 1 | (1 << 21));
    assert(rv.fp == CPU_FP_DOUBLE && rv.vector && rv.atomics);
    for (unsigned mode = 0; mode <= CPU_FP_DOUBLE; ++mode) {
        for (unsigned max = 0; max <= CPU_FP_DOUBLE; ++max)
            assert(cpu_select_fp((CpuFp)mode, (CpuFp)max) == (mode < max ? mode : max));
        for (unsigned flags = 0; flags < 16; ++flags)
            assert(cpu_riscv_abi_ok((CpuFp)mode, flags) == (flags / 2 <= mode));
    }
    assert(cpu_aarch64(0, 0).fp == CPU_FP_DOUBLE);
    assert(cpu_aarch64(0x110000, 2 << 20).lse);
    assert(!cpu_aarch64(0, 15 << 20).lse);
    assert(cpu_aarch64(0xf00000, 0).fp == CPU_FP_NONE);
    assert(cpu_aarch64(0x0f0000, 0).fp == CPU_FP_NONE);
    assert(cpu_x86_64(0, 0x07000001).fp == CPU_FP_DOUBLE);
    assert(cpu_x86_64(1U << 28, 0x06000001).fp == CPU_FP_NONE);
    assert(cpu_x86_64(1U << 28, 0).avx);
}
