#ifndef JOS_BOOT_ARM64_CACHE_H
#define JOS_BOOT_ARM64_CACHE_H

#include <bootinfo.h>

// Both handoff sequences run "ic iallu" with barriers before branching to
// the kernel. A single clean to PoC makes data and instructions visible there.
static void CleanDataCacheToPoC(void* address, UINT64 length) {
    if (length == 0) return;
    UINT64 ctr_el0;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr_el0));

    UINT64 d_stride = 4ULL << ((ctr_el0 >> 16) & 0xF);
    UINT64 start = (UINT64)address;
    UINT64 end = start + length;
    UINT64 addr = start & ~(d_stride - 1);
    for (; addr < end; addr += d_stride) {
        __asm__ __volatile__("dc cvac, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__("dsb sy" : : : "memory");
}
#endif
