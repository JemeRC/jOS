// VirtIO 1.x PCI capabilities. Support the modern interface of both
// transitional and non-transitional devices with firmware-assigned BARs.
#include <drivers/virtio/blk.h>
#include <drivers/bus/discovery.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <lib/klog.h>

#define REG16(base, offset) (*(volatile UINT16*)((base) + (offset)))
#define REG32(base, offset) (*(volatile UINT32*)((base) + (offset)))

static UINT32 pci_read(void* ctx, UINT32 reg) {
    VirtioPci* p = ctx;
    volatile UINT8* c = p->common;
    switch (reg) {
        case VR_STATUS: return c[20];
        case VR_FEATURE: return REG32(c, 4);
        case VR_MAX: return REG16(c, 24);
        case VR_READY: return REG16(c, 28);
        case VR_GENERATION: return c[21];
        case VR_IRQ: return *p->isr; // read-to-clear
        case VR_CAPACITY: return REG32(p->config, 0);
        case VR_CAPACITY+4: return REG32(p->config, 4);
        default: return 0;
    }
}

static void pci_write(void* ctx, UINT32 reg, UINT32 value) {
    VirtioPci* p = ctx;
    volatile UINT8* c = p->common;
    switch (reg) {
        case VR_STATUS: c[20] = (UINT8)value; break;
        case VR_FEATURE_SEL: REG32(c, 0) = value; break;
        case VR_DRIVER_SEL: REG32(c, 8) = value; break;
        case VR_DRIVER: REG32(c, 12) = value; break;
        case VR_QUEUE_SEL: REG16(c, 22) = (UINT16)value; break;
        case VR_SIZE: REG16(c, 24) = (UINT16)value; break;
        case VR_READY: {
            UINT64 off = (UINT64)REG16(c, 30) * p->multiplier;
            if (!(off & 1) && off <= p->notify_size - 2) REG16(c, 28) = (UINT16)value;
            break;
        }
        case VR_DESC: case VR_DESC+4: REG32(c, 32 + reg - VR_DESC) = value; break;
        case VR_AVAIL: case VR_AVAIL+4: REG32(c, 40 + reg - VR_AVAIL) = value; break;
        case VR_USED: case VR_USED+4: REG32(c, 48 + reg - VR_USED) = value; break;
        case VR_NOTIFY: {
            UINT64 off = (UINT64)REG16(c, 30) * p->multiplier;
            if (!(off & 1) && off <= p->notify_size - 2) REG16(p->notify, off) = (UINT16)value;
            break;
        }
    }
}

static volatile UINT8* region(const Device* d, const BootInfo* boot, UINT32 bar,
                              UINT32 off, UINT32 length) {
    if (bar >= 6 || (d->bars[bar] & 1) || (off & 3) || !length || length > 65536) return 0;
    UINT32 kind = (d->bars[bar] >> 1) & 3;
    UINT64 base = d->bars[bar] & ~15U;
    if (kind == 2 && bar < 5) base |= (UINT64)d->bars[bar+1] << 32;
    else if (kind) return 0;
    // OVMF may place a 64-bit PCI BAR above the 512 GiB pre-mapped
    // window. Only map the requested pages, never the gap up to the BAR.
    // Keep MMIO in the first 64 TiB of the x86-64 higher half.
    const UINT64 limit = 1ULL << 46;
    if (!base || base >= limit || (UINT64)off + length > limit - base) return 0;
    UINT64 start = base + off, end = start + length;
    if (boot->HhdmOffset >= VMM_KERNEL_BASE ||
        end > VMM_KERNEL_BASE - boot->HhdmOffset) return 0;
    const MemoryDescriptor* map = (const MemoryDescriptor*)
        (boot->HhdmOffset + boot->MemoryMap.DescriptorsAddress);
    UINT64 first = start & ~(PAGE_SIZE-1);
    for (UINT64 i = 0; i < boot->MemoryMap.DescriptorCount; i++) {
        UINT64 pa = map[i].PhysicalStart;
        if (map[i].Type == MEM_RESERVED || pa >= end) continue;
        if (map[i].NumberOfPages > (~0ULL-pa)/PAGE_SIZE ||
            pa + map[i].NumberOfPages * PAGE_SIZE > first) return 0;
    }
    for (UINT64 page = first; page < end; page += PAGE_SIZE)
        if (!vmm_map_page(boot->HhdmOffset + page, page, VMM_FLAG_DEVICE | VMM_FLAG_WRITE))
            return 0;
    return (volatile UINT8*)(boot->HhdmOffset + start);
}

int virtio_pci_open(const Device* d, const BootInfo* boot, VirtioPci* p, VirtioPort* out) {
    UINT16 bdf = (UINT16)d->address;
    UINT32 cmd = pci_config_read(bdf, 4);
    if (!(cmd & (1U << 20))) return 0; // no capability list
    *p = (VirtioPci){ .bdf = bdf, .command = (UINT16)cmd };
    UINT32 cap = pci_config_read(bdf, 0x34) & 0xfc;
    UINT64 visited = 0;
    while (cap) {
        if (cap < 0x40 || (visited & (1ULL << (cap/4)))) return 0;
        visited |= 1ULL << (cap/4);
        UINT32 head = pci_config_read(bdf, cap);
        UINT32 type = head >> 24, len = (head >> 16) & 255;
        if ((head & 255) == 9 && type >= 1 && type <= 4) {
            if (len < (type == 2 ? 20U : 16U) || cap + len > 256) return 0;
            UINT32 bar = pci_config_read(bdf, cap+4) & 255;
            UINT32 offset = pci_config_read(bdf, cap+8);
            UINT32 size = pci_config_read(bdf, cap+12);
            volatile UINT8* ptr = region(d, boot, bar, offset, size);
            if (!ptr) {
                klog_warn("pci", "Cannot map VirtIO capability %u BAR %u offset=%u size=%u",
                          type, bar, offset, size);
            }
            if (type == 1 && size >= 56 && !p->common) {
                p->common = ptr;
                if (ptr) klog_info("pci", "VirtIO common registers at 0x%llx",
                                   (unsigned long long)((UINT64)ptr - boot->HhdmOffset));
            }
            if (type == 2 && size >= 2 && !p->notify) {
                p->multiplier = pci_config_read(bdf, cap+16);
                p->notify_size = size;
                p->notify = ptr;
            }
            if (type == 3 && !p->isr) p->isr = ptr;
            if (type == 4 && size >= 8 && !p->config) p->config = ptr;
        }
        cap = (head >> 8) & 0xfc;
    }
    if (!p->common || !p->notify || !p->isr || !p->config) return 0;
    // Memory decoding, bus master, INTx disabled (polled queue).
    pci_command_write(bdf, p->command | 0x406);
    if ((pci_config_read(bdf, 4) & 6) != 6) {
        virtio_pci_close(p);
        return 0;
    }
    *out = (VirtioPort){ p, pci_read, pci_write, 0 };
    return 1;
}

void virtio_pci_close(VirtioPci* p) {
    pci_command_write(p->bdf, p->command);
}
