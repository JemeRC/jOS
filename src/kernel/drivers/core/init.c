#include <drivers/core/device.h>
#include <drivers/virtio/blk.h>
#include <drivers/bus/discovery.h>
#include <drivers/block/block.h>
#include <lib/klog.h>
#include <lib/panic.h>
#include <lib/string.h>
#include <mm/pmm.h>

static int acpi_discover(const BootInfo* boot) {
    const UINT8* rsdp = firmware_bytes(boot, boot->RsdpAddress, 36);
    UINT64 root;
    UINT32 width;
    if (!acpi_root(rsdp, 36, &root, &width)) return 0;
    // Do not chase an RSDP into arbitrary MMIO or reclaimed user memory.
    const MemoryDescriptor* map = (const MemoryDescriptor*)
        (boot->HhdmOffset + boot->MemoryMap.DescriptorsAddress);
    for (UINT64 i = 0; i < boot->MemoryMap.DescriptorCount; i++) {
        if (map[i].Type != MEM_ACPI_RECLAIM && map[i].Type != MEM_ACPI_NVS) continue;
        UINT64 base = map[i].PhysicalStart;
        if (root < base || map[i].NumberOfPages > ~0ULL / PAGE_SIZE) continue;
        UINT64 length = map[i].NumberOfPages * PAGE_SIZE;
        if (root - base >= length || length - (root - base) < 36) continue;
        const UINT8* table = firmware_bytes(boot, root, 36);
        if (!table) return 0;
        UINT32 size;
        memcpy(&size, table + 4, 4);
        const char* type = width == 8 ? "XSDT" : "RSDT";
        if (size < 36 || size > 65536 || size > length - (root - base) ||
            (size-36) % width || !firmware_bytes(boot, root, size) ||
            !acpi_table(table, size, type)) return 0;
        klog_info("acpi", "Validated %s with %u entries", type, (size-36)/width);
        return 1;
    }
    return 0;
}

void drivers_init(const BootInfo* boot) {
    if (!ramdisk_init()) PANIC("Cannot initialize RAM block device");
#if JOS_DEBUG
    klog_info("block", "RAM block smoke test passed");
#endif
    if (boot->RsdpAddress && !acpi_discover(boot))
        klog_warn("acpi", "Missing or unsupported root table");
    platform_discover(boot);
    if (virtio_blk_init(boot)) klog_warn("virtio", "Cannot register block driver");
    UINT32 disks = 0;
    for (UINT32 i = 0; i < device_count(); i++)
        if (device_at(i)->virtio_type == 2 && device_at(i)->block) disks++;
    klog_info("devices", "%u registered, VirtIO disks=%u", device_count(), disks);
}
