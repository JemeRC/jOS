#ifndef JOS_VIRTIO_BLK_H
#define JOS_VIRTIO_BLK_H

#include <drivers/block/block.h>
#include <drivers/core/device.h>

// The transport presents the MMIO register interface. PCI translates offsets
// and widths to the common, notify, ISR and device-specific capabilities.
enum {
    VR_FEATURE = 0x10, VR_FEATURE_SEL = 0x14, VR_DRIVER = 0x20, VR_DRIVER_SEL = 0x24,
    VR_PAGE_SIZE = 0x28, VR_QUEUE_SEL = 0x30, VR_MAX = 0x34, VR_SIZE = 0x38,
    VR_ALIGN = 0x3c, VR_PFN = 0x40, VR_READY = 0x44, VR_NOTIFY = 0x50,
    VR_IRQ = 0x60, VR_ACK = 0x64, VR_STATUS = 0x70, VR_DESC = 0x80,
    VR_AVAIL = 0x90, VR_USED = 0xa0, VR_GENERATION = 0xfc, VR_CAPACITY = 0x100
};

typedef struct {
    void* ctx;
    UINT32 (*read)(void* ctx, UINT32 reg);
    void (*write)(void* ctx, UINT32 reg, UINT32 value);
    int legacy;
} VirtioPort;

#define VQ_SIZE 8U
#define VQ_PAGES 3U
#define VQ_AVAIL (16U * VQ_SIZE)
#define VQ_USED 4096U
#define VQ_REQUEST 8192U
#define VQ_DATA (VQ_REQUEST + 16U)
#define VQ_STATUS (VQ_DATA + 512U)

typedef struct {
    UINT64 addr;
    UINT32 length;
    UINT16 flags, next;
} VirtDesc;

typedef struct {
    VirtioPort port;
    UINT64 phys;
    UINT8* dma;
    UINT16 next;
    int online;
    BlockDevice block;
} VirtioDisk;

int virtio_start(VirtioDisk* disk, VirtioPort port, UINT8* dma, UINT64 phys);
int virtio_stop(VirtioDisk* disk);
int virtio_blk_init(const BootInfo* boot);

typedef struct {
    volatile UINT8 *common, *isr, *config, *notify;
    UINT32 multiplier, notify_size;
    UINT16 bdf, command;
} VirtioPci;

int virtio_pci_open(const Device* device, const BootInfo* boot, VirtioPci* pci, VirtioPort* out);
void virtio_pci_close(VirtioPci* pci);
#endif
