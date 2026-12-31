#include <drivers/virtio/blk.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <lib/klog.h>

typedef struct {
    VirtioDisk disk;
#if defined(__x86_64__)
    VirtioPci pci;
#endif
    const Device* owner;
} Slot;

static Slot slots[4];
static const BootInfo* boot_info;

static UINT32 mmio_read(void* ctx, UINT32 reg) {
    return ((volatile UINT32*)ctx)[reg/4];
}

static void mmio_write(void* ctx, UINT32 reg, UINT32 value) {
    ((volatile UINT32*)ctx)[reg/4] = value;
}

static int open_port(Slot* slot, const Device* d, VirtioPort* out) {
#if defined(__x86_64__)
    if (d->bus == BUS_PCI) return virtio_pci_open(d, boot_info, &slot->pci, out);
#else
    (void)slot;
#endif
    if (d->bus != BUS_VIRTIO_MMIO || d->length < 0x108) return 0;
    UINT64 base = boot_info->HhdmOffset;
    UINT64 page = d->address & ~(PAGE_SIZE-1);
    void* ctx = (void*)(base + d->address);
    UINT32 version = mmio_read(ctx, 4);
    if (version != 1 && version != 2) return 0;
    if (!vmm_map_page(base+page, page, VMM_FLAG_DEVICE | VMM_FLAG_WRITE)) return 0;
    *out = (VirtioPort){ ctx, mmio_read, mmio_write, version == 1 };
    return 1;
}

static int matches(const Device* d) { return d->virtio_type == 2; }

static void release(Slot* s) {
    int stopped = virtio_stop(&s->disk);
#if defined(__x86_64__)
    if (s->owner->bus == BUS_PCI) virtio_pci_close(&s->pci);
#endif
    if (!stopped) {
        klog_error("virtio", "Reset timed out, DMA pages retained");
        return;
    }
    pmm_free_pages(s->disk.phys, VQ_PAGES);
    s->owner = 0;
}

static void detach(Device* d) {
    for (unsigned i = 0; i < sizeof(slots)/sizeof(slots[0]); i++)
        if (slots[i].owner == d) release(&slots[i]);
}

static int probe(Device* d) {
    Slot* s = 0;
    for (unsigned i = 0; i < sizeof(slots)/sizeof(slots[0]); i++)
        if (!slots[i].owner) { s = &slots[i]; break; }
    if (!s) return DEV_FULL;
    UINT64 phys = pmm_alloc_pages(VQ_PAGES);
    if (!phys) return BLOCK_IO;
    VirtioPort port;
    if (!open_port(s, d, &port) || (port.legacy && phys >> 44)) {
        klog_warn("virtio", "Cannot open transport at 0x%llx", (unsigned long long)d->address);
        pmm_free_pages(phys, VQ_PAGES);
        return BLOCK_IO;
    }
    s->owner = d;
    int rc = virtio_start(&s->disk, port, (UINT8*)(boot_info->HhdmOffset + phys), phys);
    if (rc) {
        klog_warn("virtio", "Queue setup failed (%d), status=%u max=%u ready=%u",
                  rc, port.read(port.ctx, VR_STATUS), port.read(port.ctx, VR_MAX),
                  port.read(port.ctx, port.legacy ? VR_PFN : VR_READY));
        release(s);
        return rc;
    }
    d->block = &s->disk.block;
    klog_info("virtio", "Block device ready, %llu sectors", d->block->count);
    return DEV_OK;
}

int virtio_blk_init(const BootInfo* boot) {
    static const Driver driver = { "virtio-blk", matches, probe, detach };
    boot_info = boot;
    return driver_register(&driver);
}
