#include <drivers/bus/discovery.h>
#include <drivers/core/device.h>

UINT32 virtio_pci_type(UINT32 vendor, UINT32 id) {
    if (vendor != 0x1af4) return 0;
    if (id > 0x1040 && id <= 0x107f) return id - 0x1040;
    switch (id) {
        case 0x1000: return 1; // transitional network
        case 0x1001: return 2; // transitional block
        case 0x1002: return 5;
        case 0x1003: return 3;
        case 0x1004: return 8;
        case 0x1005: return 4;
        case 0x1009: return 9;
        default: return 0;
    }
}

int virtio_mmio_register(UINT64 addr, UINT64 length, UINT32 magic, UINT32 version,
                         UINT32 type, UINT32 vendor) {
    if (length < 0x100 || (addr & 3) || magic != 0x74726976 ||
        (version != 1 && version != 2)) return DEV_INVALID;
    if (!type) return DEV_OK; // Unpopulated transport.
    Device d = {
        .bus = BUS_VIRTIO_MMIO, .name = type == 2 ? "virtio-blk" : "virtio",
        .address = addr, .length = length, .id = type, .vendor = vendor,
        .virtio_type = type, .irq = 0xff
    };
    return device_register(&d);
}
