#ifndef JOS_EXT2_INTERNAL_H
#define JOS_EXT2_INTERNAL_H

#include <fs/volume.h>
#include <lib/string.h>
#include <mm/kheap.h>

// Classic, little-endian ext2. Decode fields explicitly rather than
// overlaying compiler-specific, potentially unaligned structs on disk data.
static inline UINT16 ext16(const UINT8* p) {
    return p[0] | ((UINT16)p[1] << 8);
}

static inline UINT32 ext32(const UINT8* p) {
    return ext16(p) | ((UINT32)ext16(p+2) << 16);
}

typedef struct {
    UINT32 blocks_map, inodes_map, table;
    UINT32 first_data;  // End of the optional backup superblock and GDT area
} ExtGroup;

typedef struct {
    UINT64 size;
    UINT32 type, mode, pointers[15];
} ExtInode;

typedef struct {
    Mutex lock;
    VfsNode* part;  // Boot-lifetime partition view
    UINT32 block_size, blocks, first, free_blocks, per_group;
    UINT32 inodes, inode_size, inodes_per_group, table_blocks;
    UINT32 groups, reserved_gdt, ro_features, filetype;
    UINT32 open_nodes;
    ExtGroup* group;
    // One workspace per mount, independent of kernel stack size.
    UINT8 directory[4096];
    // A read-only partition is immutable for the lifetime of a mount.
    // The volume lock serializes lookup, refill and replacement.
    struct {
        UINT64 tag;  // Sector number + 1, zero for an empty slot
        UINT8 data[512];
    } cache[16];
    unsigned victim;
} ExtVolume;

int ext_geometry(ExtVolume* v);
int ext_inode(ExtVolume* v, UINT32 number, ExtInode* inode);
long ext_read(ExtVolume* v, const ExtInode* inode, UINT64 offset, void* out, UINT64 length);

#endif
