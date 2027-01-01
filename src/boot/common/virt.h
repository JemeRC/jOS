// Physical placement on the two QEMU virt boards.
#ifndef JOS_BOOT_VIRT_H
#define JOS_BOOT_VIRT_H

#include "fat.h"

typedef struct {
    const UINT8 *base;
    UINT32 sectors;
} BootRamDisk;

static int boot_ram_read(void *ctx, UINT32 lba, UINT32 count, void *out) {
    const BootRamDisk *disk = ctx;
    if (lba >= disk->sectors || count > disk->sectors - lba || count > ~0U / 512)
        return 0;
    boot_copy(out, disk->base + (UINT64)lba * 512, count * 512);
    return 1;
}

// Input descriptors have already been split around live allocations.
// Prefer the link address when possible, otherwise take the first aligned fit.
static UINT64 boot_find_space(const MemoryDescriptor *map, UINT64 entries,
                              UINT64 size, UINT64 align, UINT64 preferred) {
    if (!size || !align || (align & (align - 1))) return 0;
    UINT64 first = 0;
    for (UINT64 i = 0; i < entries; ++i) {
        UINT64 lo = map[i].PhysicalStart;
        UINT64 pages = map[i].NumberOfPages;
        if (map[i].Type != MEM_USABLE || pages > (~0ULL - lo) / 4096) continue;
        UINT64 bytes = pages * 4096;
        if (bytes < size) continue;
        if (preferred && !(preferred & (align - 1)) &&
            preferred >= lo && preferred - lo <= bytes - size) return preferred;
        UINT64 start = (lo + align - 1) & ~(align - 1);
        if (!first && start && start >= lo && start - lo <= bytes - size) first = start;
    }
    return first;
}
#endif
