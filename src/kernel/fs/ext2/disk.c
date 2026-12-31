// Read-only block mapping for classic ext2. Nothing in this layer writes
// metadata, updates access times, or submits requests outside the partition.
#include <fs/ext2/internal.h>

#define EXT2_MAX_GROUPS 4096U
#define EXT2_SPARSE 1U
#define EXT2_LARGE  2U

static int read_at(ExtVolume* v, UINT64 pos, void* buf, UINT32 n) {
    VfsNode* d = v->part;
    if (pos > d->size || n > d->size - pos) return VFS_ERR_IO;
    UINT8* out = buf;
    const unsigned slots = sizeof(v->cache)/sizeof(v->cache[0]);
    while (n) {
        UINT64 sector = pos/512;
        UINT32 skip = pos%512, take = 512-skip;
        if (take > n) take = n;
        unsigned i = 0;
        while (i < slots && v->cache[i].tag != sector+1) ++i;
        if (i == slots) {
            i = v->victim;
            v->victim = (i+1)%slots;
            v->cache[i].tag = 0;
            if (sector >= d->size/512 ||
                d->ops->read(d,sector*512,v->cache[i].data,512) != 512)
                return VFS_ERR_IO;
            v->cache[i].tag = sector+1;
        }
        memcpy(out,v->cache[i].data+skip,take);
        out += take;
        pos += take;
        n -= take;
    }
    return 0;
}

static int power_of(UINT32 n, UINT32 base) {
    while (n > 1 && !(n % base)) n /= base;
    return n == 1;
}

static int load_groups(ExtVolume* v) {
    UINT32 desc_blocks = (v->groups*32 + v->block_size-1) / v->block_size;
    UINT64 gdt = (UINT64)(v->first+1)*v->block_size;
    v->group = kzalloc(sizeof(ExtGroup)*v->groups);
    if (!v->group) return VFS_ERR_NOMEM;
    for (UINT32 i = 0; i < v->groups; ++i) {
        UINT8 desc[32];
        if (read_at(v,gdt+32*i,desc,sizeof(desc))) return VFS_ERR_IO;
        ExtGroup* g = &v->group[i];
        g->blocks_map = ext32(desc);
        g->inodes_map = ext32(desc+4);
        g->table = ext32(desc+8);
        UINT32 start = v->first + i*v->per_group;
        UINT32 end = i+1 == v->groups ? v->blocks : start+v->per_group;
        int backup = !(v->ro_features & EXT2_SPARSE) || i < 2 ||
                     power_of(i,3) || power_of(i,5) || power_of(i,7);
        g->first_data = start + (backup ? 1 + desc_blocks + v->reserved_gdt : 0);
        if (g->first_data >= end || g->blocks_map < g->first_data || g->blocks_map >= end ||
            g->inodes_map < g->first_data || g->inodes_map >= end ||
            g->blocks_map == g->inodes_map || g->table < g->first_data ||
            g->table >= end || v->table_blocks > end-g->table ||
            (g->blocks_map >= g->table && g->blocks_map-g->table < v->table_blocks) ||
            (g->inodes_map >= g->table && g->inodes_map-g->table < v->table_blocks))
            return VFS_ERR_IO;
    }
    return 0;
}

int ext_geometry(ExtVolume* v) {
    UINT8 s[256];
    if (read_at(v,1024,s,sizeof(s))) return VFS_ERR_IO;
    UINT32 shift = ext32(s+24), rev = ext32(s+76);
    if (ext16(s+56) != 0xef53 || ext16(s+58) != 1 || shift > 2 ||
        ext32(s+28) != shift || rev > 1) return VFS_ERR_INVAL;

    // Reject journals, extents, 64-bit descriptors, checksums and other
    // unknown layouts. Never attempt journal replay or filesystem repair.
    UINT32 compat = ext32(s+92), incompat = ext32(s+96);
    v->ro_features = ext32(s+100);
    if ((!rev && (compat || incompat || v->ro_features)) ||
        (compat & ~0x38U) || (incompat & ~2U) ||
        (v->ro_features & ~(EXT2_SPARSE | EXT2_LARGE))) return VFS_ERR_INVAL;
    v->filetype = incompat & 2U;
    v->reserved_gdt = (compat & 0x10U) ? ext16(s+206) : 0;
    v->inodes = ext32(s);
    v->blocks = ext32(s+4);
    v->free_blocks = ext32(s+12);
    v->first = ext32(s+20);
    v->block_size = 1024U << shift;
    v->per_group = ext32(s+32);
    v->inodes_per_group = ext32(s+40);
    v->inode_size = rev ? ext16(s+88) : 128;
    if (v->first != (shift == 0) || v->blocks <= v->first+2 ||
        v->blocks > v->part->size/v->block_size || v->free_blocks > v->blocks ||
        !v->per_group || v->per_group > v->block_size*8 || v->per_group != ext32(s+36) ||
        !v->inodes_per_group || v->inodes_per_group > v->block_size*8 ||
        v->inodes < 2 || v->inode_size < 128 || v->inode_size > v->block_size ||
        (v->inode_size & (v->inode_size-1))) return VFS_ERR_INVAL;
    v->groups = (v->blocks-1-v->first)/v->per_group + 1;
    if (v->groups > EXT2_MAX_GROUPS ||
        v->inodes != v->inodes_per_group*v->groups) return VFS_ERR_INVAL;
    v->table_blocks = (v->inodes_per_group*v->inode_size+v->block_size-1)/v->block_size;
    return load_groups(v);
}

static int allocated(ExtVolume* v, UINT32 bitmap, UINT32 bit) {
    UINT8 byte;
    if (read_at(v,(UINT64)bitmap*v->block_size+bit/8,&byte,1)) return 0;
    return (byte >> (bit%8)) & 1;
}

int ext_inode(ExtVolume* v, UINT32 number, ExtInode* inode) {
    if (!number || number > v->inodes) return VFS_ERR_IO;
    const ExtGroup* g = &v->group[(number-1)/v->inodes_per_group];
    UINT32 index = (number-1)%v->inodes_per_group;
    if (!allocated(v,g->inodes_map,index)) return VFS_ERR_IO;
    UINT8 raw[128];
    UINT64 pos = (UINT64)g->table*v->block_size + index*v->inode_size;
    if (read_at(v,pos,raw,sizeof(raw)) || ext32(raw+20) || !ext16(raw+26)) return VFS_ERR_IO;
    UINT16 mode = ext16(raw);
    if ((mode & 0170000) == 0100000) inode->type = VFS_NODE_FILE;
    else if ((mode & 0170000) == 0040000) inode->type = VFS_NODE_DIR;
    else return VFS_ERR_NOSYS;  // No symlink, device or socket interpretation
    if (ext32(raw+32) & (0x4U | 0x80000U | 0x10000000U)) return VFS_ERR_IO;
    inode->mode = mode & 0555;
    inode->size = ext32(raw+4);
    if (inode->type == VFS_NODE_FILE && (v->ro_features & EXT2_LARGE))
        inode->size |= (UINT64)ext32(raw+108) << 32;
    if (inode->type == VFS_NODE_DIR &&
        (!inode->size || inode->size % v->block_size || inode->size > 16U*1024*1024))
        return VFS_ERR_IO;
    UINT64 width = v->block_size/4;
    if (inode->size > (12+width+width*width+width*width*width)*v->block_size)
        return VFS_ERR_IO;
    for (unsigned i = 0; i < 15; ++i) inode->pointers[i] = ext32(raw+40+4*i);
    return 0;
}

static int valid_block(ExtVolume* v, UINT32 b) {
    if (b < v->first || b >= v->blocks) return 0;
    ExtGroup* g = &v->group[(b-v->first)/v->per_group];
    return b >= g->first_data && b != g->blocks_map && b != g->inodes_map &&
           (b < g->table || b-g->table >= v->table_blocks) &&
           allocated(v,g->blocks_map,(b-v->first)%v->per_group);
}

// Follow at most three indirect pointers. A zero pointer denotes an
// entire sparse subtree. Directories must have storage for every block.
static int map_block(ExtVolume* v, const ExtInode* inode, UINT64 index, UINT32* out) {
    UINT32 b;
    if (index < 12) b = inode->pointers[index];
    else {
        index -= 12;
        UINT64 width = v->block_size/4, span = width;
        unsigned level = 1;
        while (index >= span && level < 3) {
            index -= span;
            span *= width;
            ++level;
        }
        if (index >= span) return VFS_ERR_IO;
        b = inode->pointers[11+level];
        UINT32 parents[3];
        for (unsigned i = 0; i < level && b; ++i) {
            if (!valid_block(v,b)) return VFS_ERR_IO;
            parents[i] = b;
            span /= width;
            UINT8 raw[4];
            UINT64 at = (UINT64)b*v->block_size + (index/span)*4;
            if (read_at(v,at,raw,4)) return VFS_ERR_IO;
            index %= span;
            b = ext32(raw);
            for (unsigned j = 0; j <= i; ++j)
                if (b == parents[j]) return VFS_ERR_IO;
        }
    }
    if (b ? !valid_block(v,b) : inode->type == VFS_NODE_DIR) return VFS_ERR_IO;
    *out = b;
    return 0;
}

long ext_read(ExtVolume* v, const ExtInode* inode, UINT64 offset, void* out, UINT64 length) {
    if (offset >= inode->size) return 0;
    if (length > inode->size-offset) length = inode->size-offset;
    UINT64 done = 0;
    while (done < length) {
        UINT32 b, start = offset%v->block_size, n = v->block_size-start;
        if (n > length-done) n = (UINT32)(length-done);
        if (map_block(v,inode,offset/v->block_size,&b)) return done ? (long)done : VFS_ERR_IO;
        UINT8* dest = (UINT8*)out + done;
        if (!b) memset(dest,0,n);
        else if (read_at(v,(UINT64)b*v->block_size+start,dest,n))
            return done ? (long)done : VFS_ERR_IO;
        offset += n;
        done += n;
    }
    return (long)done;
}
