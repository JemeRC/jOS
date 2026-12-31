// FAT32 geometry, chain ownership checks and write-through cluster allocation.
// FAT entries are cached in memory. All changes are mirrored synchronously.
#include <fs/fat32/internal.h>

#define CLUSTER_LIMIT (1U << 20)

// The volume mutex protects each set. Mounts are private until validated.
// The FAT has its own in-memory representation. Bypass the cache for both
// mirrors and the reserved area so their reads always reach the device.
static FatSector* cache_slot(FatVolume* v, UINT32 lba) {
    if (lba < v->data) return 0;
    FatCacheSet* set = &v->cache[lba % FAT_CACHE_SETS];
    unsigned i = set->way[0].lba == lba ? 0 :
                 set->way[1].lba == lba ? 1 : set->victim;
    set->victim = i ^ 1U;
    return &set->way[i];
}

static void remember(FatSector* slot, UINT32 lba, const void* data) {
    if (!slot) return;
    memcpy(slot->bytes, data, FAT_SECTOR);
    slot->lba = lba;
}

int fat_read_sector(FatVolume* v, UINT32 lba, void* data) {
    if (v->failed || lba >= v->sectors) {
        v->failed = 1;
        return VFS_ERR_IO;
    }
    FatSector* slot = cache_slot(v,lba);
    if (slot && slot->lba == lba) {
        memcpy(data,slot->bytes,FAT_SECTOR);
        return 0;
    }
    if (v->device->ops->read(v->device, (UINT64)lba*512, data, 512) != 512) {
        v->failed = 1;
        return VFS_ERR_IO;
    }
    remember(slot,lba,data);
    return 0;
}

int fat_write_sector(FatVolume* v, UINT32 lba, const void* data) {
    int rc = fat_writable(v);
    if (rc) return rc;
    if (lba >= v->sectors ||
        v->device->ops->write(v->device, (UINT64)lba*512, data, 512) != 512) {
        // A failed write can leave one copy ahead of the other. Stop using
        // this cache instead of continuing with an uncertain FAT.
        v->failed = 1;
        return VFS_ERR_IO;
    }
    // Write through first, then publish the new bytes to readers.
    remember(cache_slot(v,lba),lba,data);
    return 0;
}

// Mark every reachable chain exactly once. A repeated cluster means either
// a cycle or a cross-link. Iterate directories without using the kernel stack.
static int claim(FatVolume* v, UINT8* seen, UINT32 c, UINT32 needed) {
    if (!c) return needed ? VFS_ERR_IO : 0;
    for (;;) {
        if (c < 2 || c >= v->limit || seen[c]) return VFS_ERR_IO;
        seen[c] = 1;
        if (needed) --needed;
        c = next_cluster(v, c);
        if (c >= FAT_EOC) return needed ? VFS_ERR_IO : 0;
    }
}

static int validate_tree(FatVolume* v, UINT8* seen, UINT32* pending) {
    UINT32 depth = 0;
    UINT32 root = v->root.cluster;
    if (claim(v, seen, root, 1)) return VFS_ERR_IO;
    pending[depth++] = root;
    while (depth) {
        UINT32 c = pending[--depth];
        int end = 0;
        for (; !end && c < FAT_EOC; c = next_cluster(v,c)) {
            for (UINT32 s = 0; !end && s < v->spc; s++) {
                UINT8 data[512];
                if (fat_read_sector(v, cluster_sector(v,c)+s, data)) return VFS_ERR_IO;
                for (unsigned i = 0; i < 512; i += 32) {
                    const UINT8* e = data+i;
                    if (!e[0]) { end = 1; break; }
                    if (e[0] == 0xe5 || (e[11] & 8)) continue; // deleted, label or LFN
                    if (e[0] == '.') {
                        if (memcmp(e,".          ",11) && memcmp(e,"..         ",11))
                            return VFS_ERR_IO;
                        continue;
                    }
                    UINT32 first = first_cluster(e);
                    int dir = e[11] & FAT_DIR;
                    if (claim(v, seen, first, dir ? 1 : clusters_for(v,get32(e+28))))
                        return VFS_ERR_IO;
                    // Each queued directory owns at least one distinct cluster.
                    if (dir) pending[depth++] = first;
                }
            }
        }
    }
    return 0;
}

static int valid_info(const UINT8* data) {
    return get32(data) == 0x41615252 && get32(data+484) == 0x61417272 &&
           get32(data+508) == 0xaa550000;
}

int fat_load(FatVolume* v) {
    UINT8 boot[512], buf[512];
    VfsNode* dev = v->device;
    if (dev->ops->read(dev, 0, boot, sizeof(boot)) != 512) return VFS_ERR_IO;
    v->spc = boot[13];
    v->reserved = get16(boot+14);
    v->tables = boot[16];
    v->sectors = get32(boot+32);
    v->table_size = get32(boot+36);
    v->root.cluster = get32(boot+44);
    UINT64 start = v->reserved + (UINT64)v->tables*v->table_size;
    if (get16(boot+510) != 0xaa55 || get16(boot+11) != 512 ||
        !v->spc || v->spc > 128 || (v->spc & (v->spc-1)) || !v->reserved ||
        (v->tables != 1 && v->tables != 2) || !v->table_size ||
        get16(boot+17) || get16(boot+19) || get16(boot+22) || get16(boot+42) ||
        (get16(boot+40) & 0x80) || start >= v->sectors ||
        v->sectors > dev->size/512) return VFS_ERR_INVAL;
    v->data = (UINT32)start;
    UINT32 clusters = (v->sectors-v->data)/v->spc;
    if (clusters < 65525 || clusters > CLUSTER_LIMIT ||
        clusters+2 > (UINT64)v->table_size*128) return VFS_ERR_INVAL;
    v->limit = clusters+2;
    v->hint = 2;
    UINT32 pages = (v->limit+127)/128;
    v->fat = kmalloc((UINT64)pages*512);
    if (!v->fat) return VFS_ERR_NOMEM;
    for (UINT32 i = 0; i < pages; ++i) {
        UINT32* page = v->fat+i*128;
        if (fat_read_sector(v, v->reserved+i, page)) return VFS_ERR_IO;
        if (v->tables == 2 &&
            (fat_read_sector(v, v->reserved+v->table_size+i, buf) || memcmp(buf,page,512)))
            return VFS_ERR_IO;
    }
    if ((v->fat[0] & FAT_MASK) != (0x0fffff00U | boot[21]) ||
        (v->fat[1] & FAT_MASK) < FAT_EOC) return VFS_ERR_IO;
    for (UINT32 c = 2; c < v->limit; ++c)
        if (!next_cluster(v,c)) ++v->free_count;

    // Free space comes from the actual FAT, never from advisory FSInfo data.
    UINT32 info = get16(boot+48), backup = get16(boot+50);
    if (info && info < v->reserved) {
        if (fat_read_sector(v, info, buf)) return VFS_ERR_IO;
        if (valid_info(buf)) v->info = info;
        if (v->info && backup && backup+info < v->reserved) {
            if (fat_read_sector(v, backup+info, buf)) return VFS_ERR_IO;
            if (valid_info(buf)) v->backup_info = backup+info;
        }
    }
    UINT8* seen = kzalloc(v->limit);
    UINT32* queue = kmalloc(v->limit*sizeof(UINT32));
    int rc = seen && queue ? validate_tree(v,seen,queue) : VFS_ERR_NOMEM;
    kfree(seen);
    kfree(queue);
    return rc;
}

static int flush_links(FatVolume* v, UINT32 page) {
    for (UINT32 i = 0; i < v->tables; ++i)
        if (fat_write_sector(v, v->reserved+i*v->table_size+page, v->fat+page*128))
            return VFS_ERR_IO;
    v->dirty = 1;
    return 0;
}

static int set_link(FatVolume* v, UINT32 c, UINT32 value) {
    v->fat[c] = (v->fat[c] & ~FAT_MASK) | value;
    return flush_links(v,c/128);
}

// Grow to at least count clusters. Check capacity before changing any link.
int fat_extend(FatVolume* v, UINT32* first, UINT32 count) {
    UINT32 last = 0;
    for (UINT32 c = *first; count && c && c < FAT_EOC; c = next_cluster(v,c)) {
        last = c;
        --count;
    }
    if (count > v->free_count) return VFS_ERR_NOSPC;
    static const UINT8 zero[512];
    while (count) {
        while (next_cluster(v,v->hint)) {
            if (++v->hint == v->limit) v->hint = 2;
        }
        // A run never crosses a FAT sector. Zero every new data cluster,
        // persist both copies of the detached run, then attach it to the
        // live chain. A failed mirror write stops all further volume I/O.
        UINT32 start = v->hint, end = start;
        do {
            for (UINT32 s = 0; s < v->spc; ++s)
                if (fat_write_sector(v,cluster_sector(v,end)+s,zero)) return VFS_ERR_IO;
            ++end;
        } while (end-start < count && end < v->limit && end/128 == start/128 &&
                 !next_cluster(v,end));
        for (UINT32 c = start; c < end; ++c)
            v->fat[c] = (v->fat[c] & ~FAT_MASK) | (c+1 < end ? c+1 : FAT_MASK);
        if (flush_links(v,start/128)) return VFS_ERR_IO;
        if (!last) *first = start;
        else if (set_link(v,last,start)) return VFS_ERR_IO;
        last = end-1;
        v->free_count -= end-start;
        count -= end-start;
        v->hint = end == v->limit ? 2 : end;
    }
    return 0;
}

// Publish a shorter length or delete the directory entry before freeing data.
int fat_shrink(FatVolume* v, UINT32 first, UINT32 count) {
    UINT32 last = 0, c = first;
    while (count && c && c < FAT_EOC) {
        last = c;
        c = next_cluster(v,c);
        --count;
    }
    if (!c || c >= FAT_EOC) return 0;
    if (last && set_link(v,last,FAT_MASK)) return VFS_ERR_IO;
    while (c < FAT_EOC) {
        // The entire suffix is already unreachable. Flush each visited
        // sector once, even if the chain is fragmented within that sector.
        UINT32 page = c/128;
        do {
            UINT32 next = next_cluster(v,c);
            v->fat[c] &= ~FAT_MASK;
            if (c < v->hint) v->hint = c;
            ++v->free_count;
            c = next;
        } while (c < FAT_EOC && c/128 == page);
        if (flush_links(v,page)) return VFS_ERR_IO;
    }
    return 0;
}

int fat32_sync(VfsNode* root) {
    FatVolume* v = ((FatNode*)root->fs_data)->volume;
    mutex_lock(&v->lock);
    // VirtIO already flushes each write. Commit advisory metadata as a barrier.
    if (!v->failed && v->dirty && v->info) {
        UINT8 buf[512];
        UINT32 sectors[] = {v->info, v->backup_info};
        for (unsigned i = 0; i < 2 && sectors[i]; ++i) {
            if (fat_read_sector(v,sectors[i],buf)) break;
            put32(buf+488, v->free_count);
            put32(buf+492, 0xffffffffU);
            if (fat_write_sector(v,sectors[i],buf)) break;
        }
    }
    int rc = v->failed ? VFS_ERR_IO : 0;
    if (!rc) v->dirty = 0;
    mutex_unlock(&v->lock);
    return rc;
}
