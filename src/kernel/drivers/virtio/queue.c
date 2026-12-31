// QEMU coherent DMA. One synchronous request per disk, serialized by caller.
// Only the three reserved physical pages are ever shared with the device.
#include <drivers/virtio/blk.h>
#include <lib/string.h>
#include <lib/klog.h>
#include <arch/time.h>

enum { ACK = 1, DRIVER = 2, DRIVER_OK = 4, FEATURES_OK = 8, FAILED = 128, NEED_RESET = 64 };
enum { FEATURE_RO = 1U << 5, FEATURE_FLUSH = 1U << 9 };
enum { REQ_IN = 0, REQ_OUT = 1, REQ_FLUSH = 4, DESC_NEXT = 1, DESC_WRITE = 2 };
typedef struct { UINT16 flags, index, head[VQ_SIZE]; } Available;
typedef struct { UINT32 id, length; } Completion;
typedef struct { UINT16 flags, index; Completion entries[VQ_SIZE]; } Used;
typedef struct { UINT32 type, reserved; UINT64 sector; } Request;

_Static_assert(sizeof(VirtDesc) == 16 && sizeof(Request) == 16, "VirtIO layout");
_Static_assert(VQ_STATUS < VQ_PAGES * 4096 && VQ_AVAIL + sizeof(Available) <= VQ_USED,
               "VirtIO DMA bounds");

static inline void barrier(void) {
#if defined(__riscv)
    __asm__ volatile("fence iorw, iorw" ::: "memory");
#elif defined(__aarch64__)
    __asm__ volatile("dmb sy" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static UINT32 get(VirtioDisk* d, UINT32 reg) {
    return d->port.read(d->port.ctx, reg);
}
static void put(VirtioDisk* d, UINT32 reg, UINT32 value) {
    d->port.write(d->port.ctx, reg, value);
}
static void addr(VirtioDisk* d, UINT32 reg, UINT64 pa) {
    put(d, reg, (UINT32)pa);
    put(d, reg + 4, (UINT32)(pa >> 32));
}

int virtio_stop(VirtioDisk* d) {
    d->online = 0;
    put(d, VR_STATUS, 0);
    for (unsigned i = 0; i < 100000; i++) {
        if (!get(d, VR_STATUS)) {
            barrier();
            return 1;
        }
    }
    return 0; // The owner must retain the DMA memory if reset was not confirmed.
}

static int offline(VirtioDisk* d) {
    virtio_stop(d);
    return BLOCK_IO;
}

static int submit(VirtioDisk* d, UINT32 type, UINT64 sector, void* dst, const void* src) {
    if (!d->online) return BLOCK_IO;
    UINT32 state = get(d, VR_STATUS);
    if (!(state & DRIVER_OK) || (state & (FAILED | NEED_RESET))) return offline(d);
    VirtDesc* desc = (VirtDesc*)d->dma;
    volatile Available* avail = (volatile Available*)(d->dma + VQ_AVAIL);
    volatile Used* used = (volatile Used*)(d->dma + VQ_USED);
    volatile UINT8* result = d->dma + VQ_STATUS;
    Request* req = (Request*)(d->dma + VQ_REQUEST);
    *req = (Request){ type, 0, sector };
    if (src) memcpy(d->dma + VQ_DATA, src, 512);
    *result = 0xff;
    desc[0] = (VirtDesc){ d->phys + VQ_REQUEST, 16, DESC_NEXT, type == REQ_FLUSH ? 2 : 1 };
    desc[1] = (VirtDesc){ d->phys + VQ_DATA, 512, DESC_NEXT | (dst ? DESC_WRITE : 0), 2 };
    desc[2] = (VirtDesc){ d->phys + VQ_STATUS, 1, DESC_WRITE, 0 };
    UINT16 slot = d->next % VQ_SIZE;
    avail->head[slot] = 0;
    barrier();
    avail->index = ++d->next;
    barrier();
    put(d, VR_NOTIFY, 0);
    // The host can deschedule its I/O thread during a flush. Use elapsed
    // time while the guest clock advances, with a separate watchdog for
    // an IRQ-masked PIT. Sample the device status between polling batches.
    UINT64 start = time_get_ms(), previous = start;
    UINT32 stagnant = 0;
    while (used->index != d->next) {
        for (unsigned spin = 0; spin < 4096 && used->index != d->next; ++spin) {}
        if (used->index == d->next) break;
        UINT64 now = time_get_ms();
        stagnant = now == previous ? stagnant + 1 : 0;
        previous = now;
        state = get(d, VR_STATUS);
        if (used->index == d->next) break;
        if (!(state & DRIVER_OK) || (state & (FAILED | NEED_RESET)) ||
            now-start >= 2000 || stagnant >= 65536) {
            klog_error("virtio", "Stopped request type=%u sector=%llu status=%u elapsed=%llu ms polls=%u",
                       type, (unsigned long long)sector, state,
                       (unsigned long long)(now-start), stagnant);
            return offline(d);
        }
    }
    barrier();
    UINT32 irq = get(d, VR_IRQ);
    if (irq) put(d, VR_ACK, irq);
    if (used->entries[slot].id || (get(d, VR_STATUS) & (FAILED | NEED_RESET)))
        return offline(d);
    if (*result) {
        klog_error("virtio", "Request type=%u sector=%llu failed with status %u",
                   type, (unsigned long long)sector, (unsigned)*result);
        return BLOCK_IO;
    }
    if (!d->port.legacy && used->entries[slot].length != (dst ? 513U : 1U)) {
        klog_error("virtio", "Invalid completion type=%u length=%u", type, used->entries[slot].length);
        return offline(d);
    }
    if (dst) memcpy(dst, d->dma + VQ_DATA, 512);
    return BLOCK_OK;
}

static int read_blocks(void* ctx, UINT64 first, UINT32 count, void* dst) {
    VirtioDisk* d = ctx;
    for (UINT32 i = 0; i < count; i++)
        if (submit(d, REQ_IN, first+i, (UINT8*)dst + 512ULL*i, 0)) return BLOCK_IO;
    return BLOCK_OK;
}

static int write_blocks(void* ctx, UINT64 first, UINT32 count, const void* src) {
    VirtioDisk* d = ctx;
    for (UINT32 i = 0; i < count; i++)
        if (submit(d, REQ_OUT, first+i, 0, (const UINT8*)src + 512ULL*i)) return BLOCK_IO;
    return submit(d, REQ_FLUSH, 0, 0, 0);
}

int virtio_start(VirtioDisk* d, VirtioPort port, UINT8* dma, UINT64 phys) {
    if (!d || !port.read || !port.write || !dma || !phys || ((phys | (UINT64)dma) & 4095) ||
        phys > ~0ULL - VQ_PAGES*4096 || (port.legacy && phys >> 44)) return BLOCK_INVALID;
    *d = (VirtioDisk){ .port = port, .phys = phys, .dma = dma };
    if (!virtio_stop(d)) return BLOCK_IO;
    memset(dma, 0, VQ_PAGES * 4096U);
    ((Available*)(dma + VQ_AVAIL))->flags = 1; // NO_INTERRUPT, poll used ring
    put(d, VR_STATUS, ACK);
    UINT32 status = ACK | DRIVER;
    put(d, VR_STATUS, status);
    put(d, VR_FEATURE_SEL, 0);
    UINT32 features = get(d, VR_FEATURE) & (FEATURE_RO | FEATURE_FLUSH);
    if (!port.legacy) {
        put(d, VR_FEATURE_SEL, 1);
        if (!(get(d, VR_FEATURE) & 1)) return BLOCK_IO; // VIRTIO_F_VERSION_1
        put(d, VR_DRIVER_SEL, 1);
        put(d, VR_DRIVER, 1);
    }
    put(d, VR_DRIVER_SEL, 0);
    put(d, VR_DRIVER, features);
    if (!port.legacy) {
        status |= FEATURES_OK;
        put(d, VR_STATUS, status);
        if (!(get(d, VR_STATUS) & FEATURES_OK)) return BLOCK_IO;
    } else put(d, VR_PAGE_SIZE, 4096);

    put(d, VR_QUEUE_SEL, 0);
    if (get(d, VR_MAX) < VQ_SIZE || get(d, port.legacy ? VR_PFN : VR_READY)) return BLOCK_IO;
    put(d, VR_SIZE, VQ_SIZE);
    barrier();
    if (port.legacy) {
        put(d, VR_ALIGN, 4096);
        put(d, VR_PFN, (UINT32)(phys >> 12));
        if (get(d, VR_PFN) != (phys >> 12)) return BLOCK_IO;
    } else {
        addr(d, VR_DESC, phys);
        addr(d, VR_AVAIL, phys + VQ_AVAIL);
        addr(d, VR_USED, phys + VQ_USED);
        put(d, VR_READY, 1);
        if (get(d, VR_READY) != 1) return BLOCK_IO;
    }
    UINT64 capacity = 0;
    for (unsigned attempt = 0; attempt < 8; attempt++) {
        UINT32 version = port.legacy ? 0 : get(d, VR_GENERATION);
        UINT64 lo = get(d, VR_CAPACITY);
        UINT64 hi = get(d, VR_CAPACITY + 4);
        if (port.legacy || version == get(d, VR_GENERATION)) {
            capacity = lo | (hi << 32);
            break;
        }
    }
    if (!capacity || capacity > 0x7fffffffffffffffULL / 512) return BLOCK_RANGE;
    status |= DRIVER_OK;
    put(d, VR_STATUS, status);
    if (get(d, VR_STATUS) != status) return BLOCK_IO;
    d->block = (BlockDevice){ capacity, 512, d, read_blocks,
        features == FEATURE_FLUSH ? write_blocks : 0 };
    d->online = 1;
    return BLOCK_OK;
}
