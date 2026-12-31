// Fixed-size seekable devfs views. Serialize all access to a disk including
// aliases of its partitions, so partial-sector updates cannot race.
#include <fs/block_nodes.h>
#include <drivers/core/device.h>
#include <drivers/block/partition.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <lib/string.h>

typedef struct {
    VfsNode node, volume;
    const BlockDevice* disk;
    UINT64 first;
    char name[16];
} View;

static View views[1 + 4*(1+PARTITION_LIMIT)];
static UINT32 count;
typedef struct {
    const char* name;
    int ambiguous;
} BootVolume;
static BootVolume home, root;
static Mutex storage_lock;

static long transfer(VfsNode* node, UINT64 offset, void* dst, const void* src, UINT64 len) {
    View* v = node->fs_data;
    if (offset >= node->size) return src ? VFS_ERR_FBIG : 0;
    if (len > node->size - offset) {
        if (src) return VFS_ERR_FBIG;
        len = node->size - offset;
    }
    UINT8 buf[512];
    UINT64 done = 0;
    mutex_lock(&storage_lock);
    while (done < len) {
        UINT64 lba = v->first + offset/512;
        UINT32 skip = (UINT32)(offset%512);
        UINT64 n = 512 - skip;
        if (n > len-done) n = len-done;
        if ((!src || n < 512) && block_read(v->disk, lba, 1, buf, sizeof(buf))) break;
        if (src) {
            memcpy(buf+skip, (const UINT8*)src+done, n);
            if (block_write(v->disk, lba, 1, buf, sizeof(buf))) break;
        } else memcpy((UINT8*)dst+done, buf+skip, n);
        offset += n;
        done += n;
    }
    mutex_unlock(&storage_lock);
    return done || !len ? (long)done : VFS_ERR_IO;
}

static long read_view(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    return transfer(node, offset, buf, 0, len);
}

static long write_view(VfsNode* node, UINT64 offset, const void* buf, UINT64 len) {
    return transfer(node, offset, 0, buf, len);
}

static const VfsOps ro = { .read = read_view, .positioned = 1 };
static const VfsOps rw = { .read = read_view, .write = write_view, .positioned = 1 };

typedef enum { RAW_ONLY, PARTITION_RO, FAT_TEST } VolumeAccess;

static void publish(const char* name, const BlockDevice* b, UINT64 first, UINT64 size,
                    int writable, VolumeAccess filesystem) {
    if (count == sizeof(views)/sizeof(views[0])) return;
    View* v = &views[count];
    *v = (View){0};
    v->disk = b;
    v->first = first;
    kformat(v->name, sizeof(v->name), "%s", name);
    writable = writable && b->write;
    vfs_node_init(&v->node, 101000U + count, VFS_NODE_DEV, writable ? 0600U : 0400U,
                  writable ? &rw : &ro, v);
    v->node.size = size * 512;
    // Private partition handle. Raw devfs access remains read-only even when
    // FAT metadata can be written. Both paths go through storage_lock.
    if (filesystem != RAW_ONLY) {
        int allow = filesystem == FAT_TEST && b->write;
        vfs_node_init(&v->volume, v->node.ino, VFS_NODE_DEV, allow ? 0600U : 0400U,
                      allow ? &rw : &ro, v);
        v->volume.size = v->node.size;
    }
    count++;
}

void block_nodes_init(void) {
    count = 0;
    home = root = (BootVolume){0};
    mutex_init(&storage_lock);
    unsigned letter = 0;
    for (UINT32 i = 0; i < device_count(); i++) {
        const Device* d = device_at(i);
        const BlockDevice* b = d->block;
        if (!b || b->size != 512 || !b->count || b->count > 0x7fffffffffffffffULL / 512) continue;
        if (d->bus == BUS_PLATFORM && !strcmp(d->name, "ram0")) {
            publish("ram0", b, 0, b->count, 1, RAW_ONLY);
            continue;
        }
        if (d->virtio_type != 2 || letter >= 4) continue;
        char disk[4] = { 'v', 'd', (char)('a'+letter++), 0 };
        publish(disk, b, 0, b->count, 0, RAW_ONLY);
        PartitionTable t;
        int rc = partition_scan(b, &t);
        if (rc) {
            klog_warn("disk", "%s: partition scan failed (%d), raw reads only", disk, rc);
            continue;
        }
        static const char* const schemes[] = { "raw", "MBR", "GPT", "degraded GPT" };
        klog_info("disk", "%s: %s, partitions=%u", disk, schemes[t.scheme], t.used);
        for (UINT32 j = 0; j < t.used; j++) {
            const Partition* part = &t.entries[j];
            char name[16];
            kformat(name, sizeof(name), "%s%u", disk, part->number);
            UINT32 index = count;
            publish(name, b, part->first, part->count, part->scratch,
                    part->scratch ? RAW_ONLY : part->fat_test ? FAT_TEST : PARTITION_RO);
            if ((part->home || part->root) && index < count) {
                BootVolume* volume = part->root ? &root : &home;
                if (volume->name) volume->ambiguous = 1;
                volume->name = views[index].name;
            }
            klog_info("disk", "%s: start=%llu sectors=%llu %s", name, part->first,
                      part->count, part->scratch && b->write ? "scratch-rw" :
                      part->fat_test && b->write ? "fat32-rw (raw ro)" : "ro");
        }
    }
}

static int boot_volume(BootVolume volume, const char** name) {
    if (volume.ambiguous) return VFS_ERR_BUSY;
    *name = volume.name;
    return volume.name != 0;
}

int block_home(const char** name) { return boot_volume(home,name); }
int block_root(const char** name) { return boot_volume(root,name); }

UINT32 block_node_count(void) { return count; }

VfsNode* block_lookup(const char* name) {
    for (UINT32 i = 0; i < count; i++)
        if (!strcmp(views[i].name, name)) return &views[i].node;
    return 0;
}

VfsNode* block_volume(const char* name) {
    for (UINT32 i = 0; i < count; i++)
        if (views[i].volume.ops && !strcmp(views[i].name, name)) return &views[i].volume;
    return 0;
}

int block_readdir(UINT64 index, VfsDirent* out) {
    if (index >= count) return 0;
    View* v = &views[index];
    out->ino = v->node.ino;
    out->type = v->node.type;
    out->size = v->node.size;
    kformat(out->name, sizeof(out->name), "%s", v->name);
    return 1;
}
