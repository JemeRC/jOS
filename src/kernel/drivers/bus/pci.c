#include <drivers/bus/discovery.h>
#include <drivers/core/device.h>

// Enumerate bus zero and configured PCI-to-PCI bridges. Never size a BAR by
// writing to it, change routing or enable DMA. Each secondary bus is visited once.
int pci_enumerate(PciRead read_config) {
    if (!read_config) return DEV_INVALID;
    UINT8 queue[256] = {0}, seen[256] = {1};
    UINT32 end = 1;
    for (UINT32 pos = 0; pos < end; pos++) {
        for (UINT32 slot = 0; slot < 32; slot++) {
            UINT32 functions = 1;
            for (UINT32 fn = 0; fn < functions; fn++) {
                UINT16 bdf = (UINT16)((queue[pos] << 8) | (slot << 3) | fn);
                UINT32 id = read_config(bdf, 0);
                if ((id & 0xffff) == 0xffff || !(id & 0xffff)) continue;
                UINT32 header = (read_config(bdf, 0x0c) >> 16) & 0xff;
                if (!fn && (header & 0x80)) functions = 8;
                header &= 0x7f;
                Device d = {
                    .bus = BUS_PCI, .address = bdf, .vendor = id & 0xffff, .id = id >> 16,
                    .pci_class = read_config(bdf, 8) >> 8, .irq = read_config(bdf, 0x3c) & 0xff
                };
                d.virtio_type = virtio_pci_type(d.vendor, d.id);
                d.name = d.virtio_type == 2 ? "virtio-blk" : d.virtio_type ? "virtio" :
                         header == 1 ? "bridge" : "pci-device";
                UINT32 bars = header == 0 ? 6 : header == 1 ? 2 : 0;
                for (UINT32 i = 0; i < bars; i++)
                    d.bars[i] = read_config(bdf, (UINT8)(0x10 + 4*i));
                int rc = device_register(&d);
                if (rc) return rc;
                if (header != 1 || (d.pci_class >> 8) != 0x0604) continue;
                UINT32 buses = read_config(bdf, 0x18);
                UINT8 secondary = (UINT8)(buses >> 8);
                if (!seen[secondary] && secondary <= (UINT8)(buses >> 16)) {
                    queue[end++] = secondary;
                    seen[secondary] = 1;
                }
            }
        }
    }
    return DEV_OK;
}
