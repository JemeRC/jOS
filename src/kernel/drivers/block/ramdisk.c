#include <drivers/core/device.h>
#include <drivers/block/block.h>
#include <lib/string.h>

// The boot smoke test never sends requests to a firmware or VirtIO disk.
#define SECTOR 512U
#define SECTORS 32U
static UINT8 storage[SECTOR * SECTORS];

static int ram_read(void* ctx, UINT64 first, UINT32 count, void* dst) {
    memcpy(dst, (UINT8*)ctx + first * SECTOR, count * SECTOR);
    return BLOCK_OK;
}

static int ram_write(void* ctx, UINT64 first, UINT32 count, const void* src) {
    memcpy((UINT8*)ctx + first * SECTOR, src, count * SECTOR);
    return BLOCK_OK;
}

static int match(const Device* d) {
    return d->bus == BUS_PLATFORM && !strcmp(d->name, "ram0");
}

static int probe(Device* d) {
    static const BlockDevice ram = { SECTORS, SECTOR, storage, ram_read, ram_write };
    d->block = &ram;
    return DEV_OK;
}

int ramdisk_init(void) {
    static const Driver driver = { "ramdisk", match, probe, 0 };
    Device desc = { .bus = BUS_PLATFORM, .name = "ram0" };
    UINT32 index = device_count();
    if (driver_register(&driver) || device_register(&desc)) return 0;
    const BlockDevice* b = device_at(index)->block;
    if (!b) return 0;
#if JOS_DEBUG
    UINT8 src[SECTOR], dst[SECTOR];
    for (unsigned i = 0; i < SECTOR; i++) src[i] = (UINT8)i;
    if (block_write(b, SECTORS - 1, 1, src, sizeof(src)) ||
        block_read(b, SECTORS - 1, 1, dst, sizeof(dst)) || memcmp(src, dst, SECTOR) ||
        block_read(b, SECTORS, 1, dst, sizeof(dst)) != BLOCK_RANGE) return 0;
    memset(storage, 0, sizeof(storage));
#endif
    return 1;
}
