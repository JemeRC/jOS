// Called with paging off, flat 32-bit segments and a private stack at 0x90000.
#include "../common/fat.h"

_Static_assert(sizeof(BootInfo) == 128 && sizeof(MemoryDescriptor) == 24, "BIOS boot ABI");

extern int bios_read(UINT64 lba, UINT32 count);

static int read_disk(void *ctx, UINT32 lba, UINT32 count, void *dst) {
    // The resident VBR contains the partition offset supplied to stage 1.
    const UINT8 *vbr = ctx;
    UINT64 start = fat32(vbr + 28);
    UINT8 *d = dst;
    if (!lba && count == 1) {
        boot_copy(d, vbr, 512);
        return 1;
    }
    while (count) {
        // EDD packet reads are limited to 127 sectors within one 64 KiB window.
        UINT32 n = count > 127 ? 127 : count;
        if (!bios_read(start + lba, n)) return 0;
        boot_copy(d, (const void *)0x60000, n * 512);
        d += n * 512;
        lba += n;
        count -= n;
    }
    return 1;
}

static int usable(const BootInfo *info, UINT64 start, UINT64 end) {
    const MemoryDescriptor *map = (const void *)(BootWord)info->MemoryMap.DescriptorsAddress;
    int covered = 0;
    for (UINT32 i = 0; i < info->MemoryMap.DescriptorCount; ++i) {
        UINT64 lo = map[i].PhysicalStart;
        UINT64 hi = lo + (map[i].NumberOfPages << 12);
        if (hi < lo) return 0;
        if (map[i].Type == MEM_USABLE) {
            if (start >= lo && end <= hi) covered = 1;
        } else if (lo < end && hi > start) return 0;
    }
    return covered;
}

// Leave a useful diagnostic on COM1 even when VBE has replaced the text console.
static int fail(const char *msg) {
    for (; *msg; ++msg) {
        UINT8 ready;
        UINT32 budget = 65536;
        do {
            __asm__ volatile ("inb %1, %0" : "=a"(ready) : "Nd"((UINT16)0x3FD));
        } while (!(ready & 0x20) && --budget);
        if (!budget) break;
        __asm__ volatile ("outb %0, %1" :: "a"(*msg), "Nd"((UINT16)0x3F8));
    }
    return 0;
}

int bios_load(void) {
    BootInfo *info = (void *)0x5000;
    UINT8 *vbr = (void *)0x7C00;
    BootFat volume;
    BootReader file;
    BootPlan plan;
    if (!fat_open(&volume, read_disk, vbr, fat32(vbr + 32), &file))
        return fail("jOS BIOS: FAT32 or disk read error\r\n");
    if (!boot_plan(&file, EM_X86_64, &plan))
        return fail("jOS BIOS: invalid or unreadable kernel ELF\r\n");
    // The initial higher-half mapping is linear at BOOT_KERNEL_BASE + physical.
    UINT64 start = plan.base - BOOT_KERNEL_BASE;
    UINT64 end = plan.end - BOOT_KERNEL_BASE;
    if (start < 0x100000 || !usable(info, start, end))
        return fail("jOS BIOS: kernel overlaps unavailable memory\r\n");
    if (!boot_load(&file, &plan, (void *)(BootWord)start, end - start))
        return fail("jOS BIOS: kernel segment read failed\r\n");
    info->KernelPhysicalBase = start;
    info->HhdmOffset = 0xFFFF800000000000ULL;
    *(volatile UINT64 *)0x5100 = plan.header.e_entry;
    return 1;
}
