#include "storage_model.h"
#include <drivers/block/partition.h>
#include <drivers/bus/discovery.h>
#include <arch/time.h>
#include <mm/vmm.h>
#include <fs/block_nodes.h>
#include <lib/klog.h>
#include <lib/kprintf.h>

static StorageModel sim;
static VirtioDisk disk;
static _Alignas(4096) UINT8 pages[3*4096];
static const char* path;
static UINT64 now;

static unsigned delayed_polls;
UINT64 time_get_ms(void) {
    if (delayed_polls) {
        // Model a delayed device completion while PIT interrupts are masked.
        if (!--delayed_polls) {
            sim.hang = 0;
            model_notify(&sim);
        }
        return now;
    }
    return now += 100;
}

static void prepare(int legacy) {
    load_model(&sim, path);
    sim.phys = 0x123450000ULL;
    sim.dma = pages;
    sim.legacy = legacy;
}

static int start(void) {
    VirtioPort port = { &sim, model_get, model_put, sim.legacy };
    return virtio_start(&disk, port, sim.dma, sim.phys);
}

static void transfers(int legacy) {
    prepare(legacy);
    assert(!start() && disk.online && disk.block.count == 4096);
    UINT8 buf[1024];
    assert(!block_read(&disk.block, 2048, 2, buf, sizeof(buf)));
    assert(!memcmp(buf, "jOS sector one\n", 15) && !memcmp(buf+512, "jOS sector two\n", 15));
    assert(!block_write(&disk.block, 100, 2, buf, sizeof(buf)));
    assert(sim.flushes == 1 && sim.writes == 2 && !sim.regs[VR_IRQ/4]);
    assert(!memcmp(sim.image+100*512, buf, sizeof(buf)));
    // Exercise both ring slot and 16-bit index rollover.
    for (unsigned i = 0; i < 65537; i++)
        assert(!block_read(&disk.block, 100, 1, buf, sizeof(buf)));
    assert(sim.reads == 65539);
    sim.fail = 1;
    memset(buf, 0x55, sizeof(buf));
    assert(block_read(&disk.block, 1, 1, buf, sizeof(buf)) == BLOCK_IO && buf[0] == 0x55);
    sim.fail = 0;
    sim.hang = 1;
    delayed_polls = 3000;
    assert(!block_read(&disk.block, 2048, 1, buf, sizeof(buf)));
    assert(!delayed_polls && disk.online && !memcmp(buf, "jOS sector one\n", 15));
    sim.hang = 1;
    assert(block_read(&disk.block, 1, 1, buf, sizeof(buf)) == BLOCK_IO && !disk.online);
    assert(block_write(&disk.block, 1, 1, buf, sizeof(buf)) == BLOCK_IO);
}

static void errors(void) {
    UINT8 buf[512];
    prepare(0);
    sim.no_version = 1;
    assert(start() == BLOCK_IO);
    prepare(0);
    sim.regs[VR_MAX/4] = 4;
    assert(start() == BLOCK_IO);
    prepare(0);
    sim.regs[VR_CAPACITY/4] = 0;
    assert(start() == BLOCK_RANGE);
    prepare(0);
    sim.features |= 32;
    assert(!start() && !disk.block.write);
    assert(block_write(&disk.block, 0, 1, buf, 512) == BLOCK_READ_ONLY);
    sim.short_reply = 1;
    assert(block_read(&disk.block, 1, 1, buf, 512) == BLOCK_IO && !disk.online);
    prepare(0);
    sim.features = 0;
    assert(!start() && !disk.block.write);
    sim.wrong_head = 1;
    assert(block_read(&disk.block, 1, 1, buf, 512) == BLOCK_IO && !disk.online);
}

static void partition_tests(void) {
    prepare(0);
    assert(!start());
    PartitionTable t;
    assert(!partition_scan(&disk.block, &t) && t.scheme == PART_GPT && t.used == 1);
    assert(t.entries[0].number == 1 && t.entries[0].first == 2048 &&
           t.entries[0].count == 2 && t.entries[0].scratch);
    sim.image[1024+64] ^= 1; // corrupt primary array, recover from backup
    assert(!partition_scan(&disk.block, &t) && t.scheme == PART_GPT_RECOVERED);
    assert(!t.entries[0].scratch);
    sim.image[4095*512+16] ^= 1; // bad backup header CRC as well
    assert(partition_scan(&disk.block, &t) && !t.used);
    sim.image[1024+64] ^= 1;
    assert(!partition_scan(&disk.block, &t) && t.scheme == PART_GPT_RECOVERED);
    assert(!t.entries[0].scratch);
    UINT8* p = sim.image + 446;
    memset(p, 0, 64);
    p[4] = 0x83; p[8] = 1; p[12] = 8;
    p[36] = 0x0c; p[40] = 10; p[44] = 2;
    assert(!partition_scan(&disk.block, &t) && t.scheme == PART_MBR && t.used == 2);
    assert(t.entries[1].number == 3 && !t.entries[1].scratch);
    p[40] = 8;
    assert(partition_scan(&disk.block, &t) && !t.used);
    p[41] = 16;
    assert(partition_scan(&disk.block, &t) && !t.used);
    sim.image[510] = 0;
    assert(!partition_scan(&disk.block, &t) && t.scheme == PART_NONE);
    assert(!sim.writes);
}

static UINT32 config[64];
static int mappings;
static UINT64 mmio_base = 0x100000;

UINT32 pci_config_read(UINT16 bdf, UINT8 off) {
    assert(bdf == 8);
    return config[off/4];
}
void pci_command_write(UINT16 bdf, UINT16 value) {
    assert(bdf == 8);
    config[1] = (config[1] & 0xffff0000) | value;
}
int vmm_map_page(UINT64 va, UINT64 pa, UINT64 flags) {
    assert(!(va & 4095) && pa >= mmio_base && pa < mmio_base + 0x4000);
    assert(flags == (VMM_FLAG_DEVICE | VMM_FLAG_WRITE));
    mappings++;
    return 1;
}

static void pci_test(void) {
    _Alignas(4096) UINT8 mmio[4*4096] = {0};
    BootInfo boot = { .HhdmOffset = (UINT64)mmio - 0x100000 };
    Device dev = { .address = 8, .bars = {0, 0, 0, 0, 0x10000c, 0} };
    VirtioPci pci;
    VirtioPort port;
    config[1] = 1 << 20;
    config[0x34/4] = 0x40;
    for (unsigned i = 0; i < 4; i++) {
        unsigned c = 16 + i*5;
        unsigned next = i == 3 ? 0 : (c+5)*4;
        config[c] = 9 | next<<8 | 20<<16 | (i+1)<<24;
        config[c+1] = 4;
        config[c+2] = 4096*i;
        config[c+3] = 4096;
        config[c+4] = 4;
    }
    assert(virtio_pci_open(&dev, &boot, &pci, &port) && mappings == 4);
    assert((config[1] & 0xffff) == 0x406);
    mmio[30] = 2;
    port.write(port.ctx, VR_NOTIFY, 13);
    assert(mmio[4096+8] == 13);
    port.write(port.ctx, VR_AVAIL+4, 17);
    assert(mmio[44] == 17);
    mmio[3*4096] = 10;
    assert(port.read(port.ctx, VR_CAPACITY) == 10);
    virtio_pci_close(&pci);
    assert(!(config[1] & 0xffff));
    // Model a firmware-assigned 64-bit BAR outside the initial direct map.
    mmio_base = (1ULL << 40) + 0x100000;
    dev.bars[5] = (UINT32)(mmio_base >> 32);
    boot.HhdmOffset = (UINT64)mmio - mmio_base;
    mappings = 0;
    assert(virtio_pci_open(&dev, &boot, &pci, &port) && mappings == 4);
    assert(port.read(port.ctx, VR_CAPACITY) == 10);
    virtio_pci_close(&pci);
    // Reject mappings into RAM, out of the window, or into the kernel.
    MemoryDescriptor ram = { .PhysicalStart = mmio_base, .NumberOfPages = 4, .Type = MEM_USABLE };
    boot.MemoryMap.DescriptorCount = 1;
    boot.MemoryMap.DescriptorsAddress = (UINT64)&ram - boot.HhdmOffset;
    mappings = 0;
    assert(!virtio_pci_open(&dev, &boot, &pci, &port) && !mappings);
    boot.MemoryMap.DescriptorCount = 0;
    dev.bars[5] = 1U << 14;
    assert(!virtio_pci_open(&dev, &boot, &pci, &port) && !mappings);
    dev.bars[5] = (UINT32)(mmio_base >> 32);
    boot.HhdmOffset = VMM_KERNEL_BASE - mmio_base;
    assert(!virtio_pci_open(&dev, &boot, &pci, &port) && !mappings);
    boot.HhdmOffset = (UINT64)mmio - mmio_base;
    config[16] = 9 | (0x40<<8) | (20<<16) | (1<<24);
    assert(!virtio_pci_open(&dev, &boot, &pci, &port));
    config[16] = 9 | (8<<16) | (1<<24);
    assert(!virtio_pci_open(&dev, &boot, &pci, &port));
}

// Model the registry and VFS entry points around the real block node operations.
static Device disks[2];
UINT32 device_count(void) { return 2; }
const Device* device_at(UINT32 i) { assert(i < 2); return &disks[i]; }
void mutex_init(Mutex* m) { m->locked = 0; }
void mutex_lock(Mutex* m) { assert(!m->locked); m->locked = 1; }
void mutex_unlock(Mutex* m) { assert(m->locked); m->locked = 0; }
void vfs_node_init(VfsNode* n, UINT64 ino, VfsNodeType type, UINT32 mode,
                   const VfsOps* ops, void* data) {
    *n = (VfsNode){ .ino = ino, .type = type, .mode = mode, .ops = ops, .fs_data = data };
}
void klog_write(LogLevel level, const char* tag, const char* fmt, ...) {
    (void)level; (void)tag; (void)fmt;
}
size_t kformat(char* out, size_t size, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, size, fmt, ap);
    va_end(ap);
    assert(n >= 0 && (size_t)n < size);
    return (size_t)n;
}

static void views_test(void) {
    prepare(0);
    assert(!start());
    BlockDevice ro = disk.block;
    ro.write = 0;
    disks[0] = (Device){ .bus = BUS_PCI, .virtio_type = 2, .block = &disk.block };
    disks[1] = (Device){ .bus = BUS_VIRTIO_MMIO, .virtio_type = 2, .block = &ro };
    block_nodes_init();
    assert(block_node_count() == 4 && !block_lookup("vda2"));
    assert(!block_lookup("vda")->ops->write && !block_lookup("vdb1")->ops->write);
    VfsNode* part = block_lookup("vda1");
    assert(part && part->size == 1024 && part->ops->positioned);
    VfsDirent dent;
    assert(block_readdir(1, &dent) && !strcmp(dent.name, "vda1"));
    assert(!block_readdir(4, &dent));
    UINT8 before[1024], after[1024];
    assert(part->ops->read(part, 0, before, sizeof(before)) == 1024);
    assert(part->ops->write(part, 510, "abcd", 4) == 4);
    assert(part->ops->read(part, 0, after, sizeof(after)) == 1024);
    memcpy(before+510, "abcd", 4);
    assert(!memcmp(before, after, sizeof(before)));
    assert(part->ops->write(part, 1022, "abcd", 4) == VFS_ERR_FBIG);
    assert(part->ops->read(part, 1022, after, 4) == 2);
    assert(part->ops->read(part, 1024, after, 1) == 0);
    sim.fail = 1;
    assert(part->ops->read(part, 0, after, 1) == VFS_ERR_IO);
    assert(sim.writes == 2 && sim.flushes == 2);
}

int main(int argc, char** argv) {
    assert(argc == 2);
    path = argv[1];
    transfers(0);
    transfers(1);
    errors();
    partition_tests();
    pci_test();
    views_test();
    puts("VirtIO queue, transport and partition tests passed");
    return 0;
}
