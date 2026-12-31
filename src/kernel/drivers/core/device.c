#include <drivers/core/device.h>
#include <drivers/block/block.h>
#include <lib/klog.h>
#include <lib/kprintf.h>
#include <lib/string.h>

static Device devices[DEVICE_MAX];
static const Driver* drivers[DRIVER_MAX];
static UINT32 ndev, ndriver;

UINT32 device_count(void) { return ndev; }
const Device* device_at(UINT32 i) { return i < ndev ? &devices[i] : 0; }

static void try_bind(Device* d, const Driver* drv) {
    if (d->driver || !drv->match(d)) return;
    int rc = drv->probe(d);
    d->probe_error = rc;
    if (rc) {
        d->block = 0;
        klog_warn("driver", "%s probe failed for %s (%d)", drv->name, d->name, rc);
        return;
    }
    d->driver = drv;
    klog_debug("driver", "Bound %s to %s", drv->name, d->name);
}

int device_register(const Device* desc) {
    if (!desc || !desc->name || !*desc->name || (unsigned)desc->bus > BUS_VIRTIO_MMIO ||
        (desc->bus == BUS_PCI && desc->address > 0xffff) ||
        (desc->bus == BUS_VIRTIO_MMIO && !desc->length) ||
        desc->length > ~0ULL - desc->address) return DEV_INVALID;
    for (UINT32 i = 0; i < ndev; i++) {
        const Device* d = &devices[i];
        if (desc->bus != d->bus) continue;
        if (d->address == desc->address) return DEV_DUPLICATE;
        if (desc->bus == BUS_VIRTIO_MMIO && desc->address < d->address + d->length &&
            d->address < desc->address + desc->length) return DEV_DUPLICATE;
    }
    if (ndev == DEVICE_MAX) return DEV_FULL;
    Device* d = &devices[ndev++];
    *d = *desc;
    d->driver = 0;
    d->block = 0;
    d->probe_error = 0;
    for (UINT32 i = 0; i < ndriver; i++) try_bind(d, drivers[i]);
    return DEV_OK;
}

int driver_register(const Driver* drv) {
    if (!drv || !drv->name || !*drv->name || !drv->match || !drv->probe) return DEV_INVALID;
    for (UINT32 i = 0; i < ndriver; i++)
        if (!strcmp(drivers[i]->name, drv->name)) return DEV_DUPLICATE;
    if (ndriver == DRIVER_MAX) return DEV_FULL;
    drivers[ndriver++] = drv;
    for (UINT32 i = 0; i < ndev; i++) try_bind(&devices[i], drv);
    return DEV_OK;
}

int driver_unregister(const Driver* drv) {
    UINT32 i = 0;
    while (i < ndriver && drivers[i] != drv) i++;
    if (i == ndriver) return DEV_MISSING;
    for (; i + 1 < ndriver; i++) drivers[i] = drivers[i+1];
    drivers[--ndriver] = 0;
    for (i = 0; i < ndev; i++) {
        Device* d = &devices[i];
        if (d->driver != drv) continue;
        if (drv->remove) drv->remove(d);
        d->driver = 0;
        d->block = 0;
        for (UINT32 j = 0; j < ndriver; j++) try_bind(d, drivers[j]);
    }
    return DEV_OK;
}

static size_t render(char* out, const Device* d) {
    const char* state = d->driver ? d->driver->name : d->probe_error ? "failed" : "unbound";
    if (d->bus == BUS_PCI)
        return kformat(out, DEVICE_LINE, "pci %02x:%02x.%u %04x:%04x class=%06x %s driver=%s\n",
                       (UINT32)d->address >> 8, (UINT32)(d->address >> 3) & 31,
                       (UINT32)d->address & 7, d->vendor, d->id, d->pci_class, d->name, state);
    if (d->bus == BUS_VIRTIO_MMIO)
        return kformat(out, DEVICE_LINE, "mmio 0x%llx size=0x%llx type=%u %s driver=%s\n",
                       d->address, d->length, d->virtio_type, d->name, state);
    if (d->block)
        return kformat(out, DEVICE_LINE, "platform %s driver=%s blocks=%llu block_size=%u\n",
                       d->name, state, d->block->count, d->block->size);
    return kformat(out, DEVICE_LINE, "platform %s driver=%s\n", d->name, state);
}

size_t devices_snapshot(char* dst, size_t capacity) {
    if (!dst || !capacity) return 0;
    size_t used = kformat(dst, capacity, "Devices: %u\n", ndev);
    for (UINT32 i = 0; i < ndev && capacity - used >= DEVICE_LINE; i++)
        used += render(dst + used, &devices[i]);
    return used;
}

void devices_dump(void) {
    char line[DEVICE_LINE];
    kprintf("Devices: %u\n", ndev);
    for (UINT32 i = 0; i < ndev; i++) {
        render(line, &devices[i]);
        kprintf("%s", line);
    }
}
