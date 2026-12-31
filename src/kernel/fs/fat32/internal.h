#ifndef JOS_FAT32_INTERNAL_H
#define JOS_FAT32_INTERNAL_H

#include <fs/fat32/fat32.h>
#include <lib/string.h>
#include <mm/kheap.h>

#define FAT_MASK 0x0fffffffU
#define FAT_EOC  0x0ffffff8U
#define FAT_DIR  0x10U
#define FAT_RO   0x01U
#define FAT_SECTOR 512U

typedef struct FatVolume FatVolume;
typedef struct FatNode {
    VfsNode node;
    FatVolume* volume;
    UINT64 slot;             // Byte offset of the directory entry
    UINT32 cluster;          // Stable for directories. Files reload from slot.
    struct FatNode* next;
} FatNode;

// Cache data and directory sectors only. LBA zero (the boot sector) is
// never in this range, so zero-filled tags mean empty on every new mount.
#define FAT_CACHE_SETS 16U
typedef struct {
    UINT32 lba;
    UINT8 bytes[FAT_SECTOR];
} FatSector;

typedef struct {
    FatSector way[2];
    unsigned victim;
} FatCacheSet;

struct FatVolume {
    Mutex lock;
    VfsNode* device;
    FatNode root;
    FatNode* handles;
    UINT32 reserved, sectors, tables, table_size, data, spc;
    UINT32 limit, free_count, hint, info, backup_info;
    UINT32* fat;
    int read_only, failed, dirty;
    FatCacheSet cache[FAT_CACHE_SETS];
};

// All supported targets are little-endian. Directory fields are unaligned.
static inline UINT16 get16(const UINT8* p) { UINT16 n; memcpy(&n,p,2); return n; }
static inline UINT32 get32(const UINT8* p) { UINT32 n; memcpy(&n,p,4); return n; }
static inline void put16(UINT8* p, UINT16 n) { memcpy(p,&n,2); }
static inline void put32(UINT8* p, UINT32 n) { memcpy(p,&n,4); }
static inline UINT32 first_cluster(const UINT8* e) {
    return ((UINT32)get16(e+20) << 16 | get16(e+26)) & FAT_MASK;
}
static inline void set_cluster(UINT8* e, UINT32 c) {
    put16(e+20, (UINT16)(c >> 16));
    put16(e+26, (UINT16)c);
}
static inline UINT32 next_cluster(FatVolume* v, UINT32 c) {
    return v->fat[c] & FAT_MASK;
}
static inline UINT32 cluster_sector(FatVolume* v, UINT32 c) {
    return v->data + (c-2)*v->spc;
}
static inline UINT32 clusters_for(FatVolume* v, UINT64 bytes) {
    return bytes ? (UINT32)((bytes-1)/(v->spc*FAT_SECTOR)+1) : 0;
}
static inline int fat_writable(FatVolume* v) {
    return v->failed ? VFS_ERR_IO : v->read_only ? VFS_ERR_ACCESS : 0;
}

int fat_load(FatVolume* v);
int fat_read_sector(FatVolume* v, UINT32 lba, void* data);
int fat_write_sector(FatVolume* v, UINT32 lba, const void* data);
int fat_extend(FatVolume* v, UINT32* first, UINT32 count);
int fat_shrink(FatVolume* v, UINT32 first, UINT32 count);

#endif
