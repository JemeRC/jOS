// QEMU virt layouts. UEFI requires explicit transport ranges from a device tree.
#include <drivers/bus/discovery.h>
#include <lib/klog.h>
#include <mm/pmm.h>
#include <mm/vmm.h>

const VirtLayout virt_arm64 = { 0x0a000000ULL, 0x200ULL, 32 };
const VirtLayout virt_rv64 = { 0x10001000ULL, 0x1000ULL, 8 };

static int transports(const BootInfo* boot, const VirtLayout* board, TransportList* list) {
    if (!boot->DtbAddress) {
        // Some ELF boot paths on virt do not provide a DTB.
        list->count = board->count;
        for (UINT32 i = 0; i < board->count; i++)
            list->ranges[i] = (MmioRange){ board->base + i*board->stride, board->stride };
        klog_info("virt", "Using direct-boot board layout");
        return 1;
    }
    const UINT8* p = firmware_bytes(boot, boot->DtbAddress, 40);
    if (!p) return 0;
    UINT32 n = ((UINT32)p[4] << 24) | ((UINT32)p[5] << 16) | (p[6] << 8) | p[7];
    if (n < 40 || n > 16U*1024*1024 || !firmware_bytes(boot, boot->DtbAddress, n)) return 0;
    return fdt_virtio(p, n, list);
}

static int discover_slot(UINT64 hhdm, const VirtLayout* board, MmioRange r) {
    // Limit discovery to known, aligned transport windows even with a DTB.
    if (r.addr < board->base || r.addr >= board->base + board->stride*board->count ||
        r.addr % board->stride || r.length != board->stride) return 0;
    UINT64 page = r.addr & ~(PAGE_SIZE - 1);
    UINT64 phys = vmm_virt_to_phys(hhdm + page);
    if (phys && phys != page) return 0;
    if (!phys && !vmm_map_page(hhdm + page, page, VMM_FLAG_DEVICE)) return 0;
    const volatile UINT32* regs = (const volatile UINT32*)(hhdm + r.addr);
    UINT32 magic = regs[0];
    if (magic != 0x74726976) return 0;
    UINT32 version = regs[1], type = regs[2], vendor = regs[3];
    return virtio_mmio_register(r.addr, r.length, magic, version, type, vendor) == 0;
}

void virt_discover(const BootInfo* boot, const VirtLayout* board) {
    if (!boot || !board || !board->stride || board->count > MAX_TRANSPORTS ||
        board->stride < 0x100 || board->stride > PAGE_SIZE ||
        (board->stride & (board->stride-1)) || (board->base & (PAGE_SIZE-1)) ||
        board->base > ~0ULL - board->stride*board->count ||
        boot->HhdmOffset > ~0ULL - board->base - board->stride*board->count) return;
    if (boot->RuntimeServices && !boot->DtbAddress) {
        klog_info("virt", "UEFI board, skipping fixed MMIO windows");
        return;
    }
    TransportList list;
    if (!transports(boot, board, &list)) {
        klog_warn("fdt", "Cannot read device tree, skipping MMIO");
        return;
    }
    UINT32 valid = 0;
    for (UINT32 i = 0; i < list.count; i++)
        valid += discover_slot(boot->HhdmOffset, board, list.ranges[i]);
    klog_info("virt", "Verified %u of %u MMIO transports", valid, list.count);
}

#if defined(__aarch64__) || defined(__riscv)
void platform_discover(const BootInfo* boot) {
#if defined(__aarch64__)
    virt_discover(boot, &virt_arm64);
#else
    virt_discover(boot, &virt_rv64);
#endif
}
#endif
