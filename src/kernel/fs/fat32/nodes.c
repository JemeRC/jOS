// FAT32 directories and file operations. All methods except
// release of the mount root take the volume mutex. No method re-enters VFS.
#include <fs/volume.h>
#include <fs/fat32/internal.h>
#include <fs/fat32/names.h>

typedef struct {
    UINT8 data[32];
    UINT64 slot;
    LongName lfn;
} Entry;

static const VfsOps dir_ops, file_ops, read_ops;

static int encode(const char* name, UINT8* e) {
    unsigned i = 0, ext = 0;
    UINT8 lower = 0, capitals = 0;
    memset(e, ' ', 11);
    for (; *name; ++name) {
        UINT8 c = (UINT8)*name;
        if (c == '.') {
            if (ext || !i || !name[1]) return VFS_ERR_INVAL;
            ext = 1;
            i = 8;
            continue;
        }
        if (i == (ext ? 11U : 8U)) return VFS_ERR_NAMETOOLONG;
        if (c <= 32 || c >= 127) return VFS_ERR_INVAL;
        for (const char* bad = "\"*+,/:;<=>?[\\]|"; *bad; ++bad)
            if (c == (UINT8)*bad) return VFS_ERR_INVAL;
        if (c >= 'a' && c <= 'z') lower |= ext ? 16 : 8;
        if (c >= 'A' && c <= 'Z') capitals |= ext ? 16 : 8;
        e[i++] = upper(c);
    }
    e[12] = lower & ~capitals;
    return i ? 0 : VFS_ERR_INVAL;
}

static void decode(const UINT8* e, char* out) {
    for (unsigned i = 0; i < 11; ++i) {
        if (e[i] == ' ') continue;
        if (i == 8) *out++ = '.';
        UINT8 c = e[i];
        if ((e[12] & (i < 8 ? 8 : 16)) && c >= 'A' && c <= 'Z') c += 'a'-'A';
        *out++ = (char)c;
    }
    *out = 0;
}

static int get_entry(FatVolume* v, UINT64 slot, UINT8* e) {
    UINT8 page[512];
    int rc = fat_read_sector(v, (UINT32)(slot/512), page);
    if (!rc) memcpy(e, page+slot%512, 32);
    return rc;
}

static int put_entry(FatVolume* v, UINT64 slot, const UINT8* e) {
    UINT8 page[512];
    UINT32 sector = (UINT32)(slot/512);
    if (fat_read_sector(v,sector,page)) return VFS_ERR_IO;
    memcpy(page+slot%512,e,32);
    return fat_write_sector(v,sector,page);
}

// Reserve both spellings for collision checks. Only the displayed name
// of a directory may be traversed, so a short alias cannot bypass a mount
// or a live working-directory check.
static int find(FatNode* dir, const char* name, UINT64 index, Entry* result) {
    FatVolume* v = dir->volume;
    UINT8 page[512];
    LongName lfn = {0};
    for (UINT32 c = dir->cluster; c < FAT_EOC; c = next_cluster(v,c)) {
        for (UINT32 s = 0; s < v->spc; ++s) {
            UINT32 lba = cluster_sector(v,c)+s;
            if (fat_read_sector(v,lba,page)) return VFS_ERR_IO;
            for (unsigned i = 0; i < 512; i += 32) {
                UINT8* e = page+i;
                UINT64 slot = (UINT64)lba*512+i;
                if (!e[0]) return VFS_ERR_NOENT;
                if (e[0] == 0xe5) { lfn.count = 0; continue; }
                if (e[11] == 0x0f) { lfn_read(&lfn,e,slot); continue; }
                if (!(e[11] & 8) && e[0] != '.') {
                    if (lfn.count > 0 && (lfn.next || lfn.checksum != lfn_checksum(e) ||
                        !valid_name(lfn.text))) lfn.count = -1;
                    char alias[13];
                    decode(e,alias);
                    if (name ? name_equal(name,alias) ||
                               (lfn.count > 0 && name_equal(name,lfn.text)) : !index--) {
                        memcpy(result->data,e,32);
                        result->slot = slot;
                        result->lfn = lfn;
                        return 0;
                    }
                }
                lfn.count = 0;
            }
        }
    }
    return VFS_ERR_NOENT;
}

// A set requires up to six consecutive entries in directory order. Extend
// by at most one cluster (at least sixteen entries) if no run is long enough.
static int reserve_slots(FatNode* dir, Entry* e, unsigned keep_free) {
    FatVolume* v = dir->volume;
    UINT8 page[512];
    unsigned have = 0;
    int tail = 0, orphan = 0;
    UINT32 c = dir->cluster;
    for (;;) {
        for (UINT32 s = 0; s < v->spc; ++s) {
            UINT32 lba = cluster_sector(v,c)+s;
            if (!tail && fat_read_sector(v,lba,page)) return VFS_ERR_IO;
            for (unsigned i = 0; i < 512; i += 32) {
                UINT8* item = page+i;
                if (!tail && !item[0]) {
                    if (orphan) return VFS_ERR_IO;
                    tail = 1;
                }
                if (!tail && (item[0] != 0xe5 || orphan)) {
                    have = 0;
                    orphan = item[0] != 0xe5 && item[11] == 0x0f;
                    continue;
                }
                UINT64 slot = (UINT64)lba*512+i;
                if (have < (unsigned)e->lfn.count) {
                    e->lfn.slot[have++] = slot;
                    continue;
                }
                e->slot = slot;
                if (!tail) return 0;
                // Keep a terminator after the new set. Old directory bytes
                // beyond the previous terminator need not have been zero.
                UINT64 following = slot+32;
                if (following == (UINT64)(cluster_sector(v,c)+v->spc)*512) {
                    UINT32 next = next_cluster(v,c);
                    if (next >= FAT_EOC) return 0;
                    following = (UINT64)cluster_sector(v,next)*512;
                }
                UINT8 end[32] = {0};
                return put_entry(v,following,end);
            }
        }
        if (next_cluster(v,c) >= FAT_EOC) {
            if (orphan) return VFS_ERR_IO;
            if (v->free_count <= keep_free) return VFS_ERR_NOSPC;
            int rc = fat_extend(v,&c,2);
            if (rc) return rc;
            tail = 1;
        }
        c = next_cluster(v,c);
    }
}

static int hidden_alias(const Entry* e, const char* name) {
    return (e->data[11] & FAT_DIR) && e->lfn.count > 0 && !name_equal(name,e->lfn.text);
}

static int prepare_name(FatNode* dir, const char* name, Entry* e) {
    if (!valid_name(name)) return VFS_ERR_INVAL;
    int rc = encode(name,e->data);
    // The short entry can represent all-uppercase or all-lowercase parts,
    // but a mixed-case name also needs its own VFAT records.
    if (!rc) {
        char spelling[13];
        decode(e->data,spelling);
        if (!strcmp(spelling,name)) return 0;
    }
    size_t n = strlen(name);
    e->lfn.count = (int)((n+12)/13);
    memcpy(e->lfn.text,name,n+1);
    if (!rc) return 0;
    for (unsigned suffix = 1; suffix <= 999999; ++suffix) {
        char alias[13];
        Entry match;
        short_alias(name,suffix,e->data);
        decode(e->data,alias);
        rc = find(dir,alias,0,&match);
        if (rc == VFS_ERR_NOENT) return 0;
        if (rc) return rc;
    }
    return VFS_ERR_NOSPC;
}

// Publish the short entry last. During removal hide it first.
static int publish_entry(FatVolume* v, const Entry* e) {
    UINT8 record[32];
    for (int i = 0; i < e->lfn.count; ++i) {
        lfn_build(record,&e->lfn,i,lfn_checksum(e->data));
        if (put_entry(v,e->lfn.slot[i],record)) return VFS_ERR_IO;
    }
    return put_entry(v,e->slot,e->data);
}

static int erase_entry(FatVolume* v, Entry* e) {
    e->data[0] = 0xe5;
    if (put_entry(v,e->slot,e->data)) return VFS_ERR_IO;
    UINT8 deleted[32] = {0xe5};
    for (int i = 0; i < e->lfn.count; ++i)
        if (put_entry(v,e->lfn.slot[i],deleted)) return VFS_ERR_IO;
    return 0;
}

static UINT64 inode(FatVolume* v, UINT64 slot) {
    return (v->device->ino << 40) | (slot/32);
}

static int open_entry(FatVolume* v, const Entry* e, VfsNode** out) {
    FatNode* h = kzalloc(sizeof(*h));
    if (!h) return VFS_ERR_NOMEM;
    int dir = e->data[11] & FAT_DIR;
    int ro = v->read_only || (e->data[11] & FAT_RO);
    h->volume = v;
    h->cluster = first_cluster(e->data);
    h->slot = e->slot;
    h->next = v->handles;
    v->handles = h;
    vfs_node_init(&h->node, inode(v,h->slot), dir ? VFS_NODE_DIR : VFS_NODE_FILE,
                  ro ? 0555 : 0755, dir ? &dir_ops : ro ? &read_ops : &file_ops, h);
    h->node.size = get32(e->data+28);
    *out = &h->node;
    return 0;
}

static void release(VfsNode* node) {
    FatNode* h = node->fs_data;
    FatVolume* v = h->volume;
    if (h == &v->root) {
        kfree(v->fat);
        kfree(v);
        return;
    }
    mutex_lock(&v->lock);
    FatNode** link = &v->handles;
    while (*link != h) link = &(*link)->next;
    *link = h->next;
    mutex_unlock(&v->lock);
    kfree(h);
}

static int lookup(VfsNode* dir, const char* name, VfsNode** out) {
    FatNode* d = dir->fs_data;
    FatVolume* v = d->volume;
    if (!valid_name(name)) return VFS_ERR_INVAL;
    Entry entry;
    mutex_lock(&v->lock);
    int rc = find(d,name,0,&entry);
    if (!rc && hidden_alias(&entry,name)) rc = VFS_ERR_NOENT;
    if (!rc) rc = open_entry(v,&entry,out);
    mutex_unlock(&v->lock);
    return rc;
}

static int list(VfsNode* dir, UINT64 index, VfsDirent* out) {
    FatNode* d = dir->fs_data;
    FatVolume* v = d->volume;
    Entry e;
    mutex_lock(&v->lock);
    int rc = find(d,0,index,&e);
    if (!rc) {
        out->ino = inode(v,e.slot);
        out->type = (e.data[11] & FAT_DIR) ? VFS_NODE_DIR : VFS_NODE_FILE;
        out->size = get32(e.data+28);
        if (e.lfn.count > 0) memcpy(out->name,e.lfn.text,strlen(e.lfn.text)+1);
        else decode(e.data,out->name);
    }
    mutex_unlock(&v->lock);
    return rc == VFS_ERR_NOENT ? 0 : rc ? rc : 1;
}

static void init_entry(UINT8* e, UINT8 attr, UINT32 cluster) {
    e[11] = attr;
    set_cluster(e,cluster);
    // No RTC yet. Use a valid FAT epoch date for creation, access and write.
    put16(e+16,33);
    put16(e+18,33);
    put16(e+24,33);
}

static int create_locked(FatNode* d, const char* name, VfsNodeType type, VfsNode** out) {
    FatVolume* v = d->volume;
    int rc = fat_writable(v);
    if (rc) return rc;
    if (!(d->node.mode & 0200)) return VFS_ERR_ACCESS;
    Entry target, e = {0};
    int dir = type == VFS_NODE_DIR;
    rc = find(d,name,0,&target);
    if (!rc) return VFS_ERR_EXIST;
    if (rc != VFS_ERR_NOENT) return rc;
    rc = prepare_name(d,name,&e);
    if (rc) return rc;
    if (dir && !v->free_count) return VFS_ERR_NOSPC;
    rc = reserve_slots(d,&e,dir);
    if (rc) return rc;
    UINT32 c = 0;
    if (dir) {
        rc = fat_extend(v,&c,1);
        if (rc) return rc;
        UINT8 page[512] = {0};
        memcpy(page,".          ",11);
        memcpy(page+32,"..         ",11);
        init_entry(page,FAT_DIR,c);
        init_entry(page+32,FAT_DIR,d == &v->root ? 0 : d->cluster);
        if (fat_write_sector(v,cluster_sector(v,c),page)) return VFS_ERR_IO;
    }
    init_entry(e.data,dir ? FAT_DIR : 0x20,c);
    rc = publish_entry(v,&e);
    if (!rc && out) {
        rc = open_entry(v,&e,out);
        if (rc) {
            if (erase_entry(v,&e) || fat_shrink(v,c,0)) return VFS_ERR_IO;
        }
    }
    return rc;
}

static int create(VfsNode* dir, const char* name, VfsNodeType type, VfsNode** out) {
    FatNode* d = dir->fs_data;
    FatVolume* v = d->volume;
    mutex_lock(&v->lock);
    int rc = create_locked(d,name,type,out);
    mutex_unlock(&v->lock);
    return rc;
}

// Unlink and same-volume file moves share the open-handle and attribute checks.
// A live handle uses its slot to see updates made through other descriptors.
static int change(FatNode* d, const char* name, FatNode* to, const char* new_name) {
    FatVolume* v = d->volume;
    int rc = fat_writable(v);
    if (rc) return rc;
    if (!(d->node.mode & 0200) || (to && !(to->node.mode & 0200))) return VFS_ERR_ACCESS;
    Entry e;
    rc = find(d,name,0,&e);
    if (rc) return rc;
    if (hidden_alias(&e,name)) return VFS_ERR_NOENT;
    if (e.lfn.count < 0 || (e.data[11] & FAT_RO)) return VFS_ERR_ACCESS;
    for (FatNode* h = v->handles; h; h = h->next)
        if (h->slot == e.slot) return VFS_ERR_BUSY;
    UINT32 c = first_cluster(e.data);
    if (e.data[11] & FAT_DIR) {
        if (to) return VFS_ERR_ISDIR;
        FatNode child = { .volume = v, .cluster = c };
        Entry item;
        rc = find(&child,0,0,&item);
        if (!rc) return VFS_ERR_NOTEMPTY;
        if (rc != VFS_ERR_NOENT) return rc;
    }
    if (to) {
        Entry target, moved = {0};
        rc = find(to,new_name,0,&target);
        if (!rc && target.slot != e.slot) return VFS_ERR_EXIST;
        if (rc && rc != VFS_ERR_NOENT) return rc;
        memcpy(moved.data,e.data,32);
        rc = prepare_name(to,new_name,&moved);
        if (rc) return rc;
        if (to->cluster == d->cluster && moved.lfn.count == e.lfn.count) {
            moved.slot = e.slot;
            memcpy(moved.lfn.slot,e.lfn.slot,sizeof(e.lfn.slot));
            return publish_entry(v,&moved);
        }
        rc = reserve_slots(to,&moved,0);
        if (rc) return rc;
        if (publish_entry(v,&moved)) return VFS_ERR_IO;
    }
    if (erase_entry(v,&e)) return VFS_ERR_IO;
    return to ? 0 : fat_shrink(v,c,0);
}

static int rename_file(VfsNode* dir, const char* name, VfsNode* to, const char* new_name) {
    FatNode* d = dir->fs_data;
    FatNode* dst = to ? to->fs_data : 0;
    if (dst && dst->volume != d->volume) return VFS_ERR_ACCESS;
    mutex_lock(&d->volume->lock);
    int rc = change(d,name,dst,new_name);
    mutex_unlock(&d->volume->lock);
    return rc;
}

static int remove_entry(VfsNode* dir, const char* name) {
    return rename_file(dir,name,0,0);
}

static int file_stat(VfsNode* node, VfsStat* out) {
    FatNode* h = node->fs_data;
    UINT8 e[32];
    mutex_lock(&h->volume->lock);
    int rc = get_entry(h->volume,h->slot,e);
    if (!rc) *out = (VfsStat){node->ino,node->type,get32(e+28),node->mode};
    mutex_unlock(&h->volume->lock);
    return rc;
}

// A null source on a write zero-fills holes, including previously truncated
// bytes in a retained cluster. Partial sectors preserve adjacent file data.
static int transfer(FatVolume* v, UINT32 first, UINT64 pos, UINT64 len,
                    UINT8* dst, const UINT8* src) {
    if (!len) return 0;
    UINT32 bytes = 512*v->spc, c = first;
    for (UINT64 skip = pos/bytes; skip && c && c < FAT_EOC; --skip)
        c = next_cluster(v,c);
    while (len) {
        if (c < 2 || c >= v->limit) return VFS_ERR_IO;
        UINT32 sector = cluster_sector(v,c) + (pos%bytes)/512;
        UINT32 off = pos%512;
        UINT32 n = len < 512-off ? (UINT32)len : 512-off;
        UINT8 buf[512];
        if ((dst || n < 512) && fat_read_sector(v,sector,buf)) return VFS_ERR_IO;
        if (dst) {
            memcpy(dst,buf+off,n);
            dst += n;
        } else {
            if (src) { memcpy(buf+off,src,n); src += n; }
            else memset(buf+off,0,n);
            if (fat_write_sector(v,sector,buf)) return VFS_ERR_IO;
        }
        pos += n;
        len -= n;
        if (!(pos%bytes)) c = next_cluster(v,c);
    }
    return 0;
}

static long read_file(VfsNode* node, UINT64 pos, void* buf, UINT64 len) {
    FatNode* h = node->fs_data;
    FatVolume* v = h->volume;
    UINT8 e[32];
    mutex_lock(&v->lock);
    int rc = get_entry(v,h->slot,e);
    if (!rc) {
        UINT32 size = get32(e+28);
        if (pos >= size) len = 0;
        else if (len > size-pos) len = size-pos;
        rc = transfer(v,first_cluster(e),pos,len,buf,0);
    }
    mutex_unlock(&v->lock);
    return rc ? rc : (long)len;
}

// buf == NULL selects truncate. An append selects EOF under the same lock.
static int update(FatNode* h, UINT64 pos, const void* buf, UINT64 len, UINT64* end) {
    FatVolume* v = h->volume;
    int rc = fat_writable(v);
    if (rc) return rc;
    UINT8 e[32];
    if (get_entry(v,h->slot,e)) return VFS_ERR_IO;
    UINT32 old = get32(e+28), first = first_cluster(e);
    if (end) pos = old;
    if (pos > 0xffffffffU || len > 0xffffffffU-pos) return VFS_ERR_FBIG;
    UINT32 size = (UINT32)(pos+len);
    if (buf && size < old) size = old;
    if (size > old) {
        rc = fat_extend(v,&first,clusters_for(v,size));
        if (rc) return rc;
        if (pos > old && transfer(v,first,old,pos-old,0,0)) return VFS_ERR_IO;
    }
    if (buf && transfer(v,first,pos,len,0,buf)) return VFS_ERR_IO;
    if (size != old) {
        set_cluster(e,size ? first : 0);
        put32(e+28,size);
        if (put_entry(v,h->slot,e)) return VFS_ERR_IO;
        if (size < old && fat_shrink(v,first,clusters_for(v,size))) return VFS_ERR_IO;
    }
    if (end) *end = size;
    return 0;
}

static long write_at(VfsNode* node, UINT64 pos, const void* buf, UINT64 len, UINT64* end) {
    FatNode* h = node->fs_data;
    mutex_lock(&h->volume->lock);
    int rc = update(h,pos,buf,len,end);
    mutex_unlock(&h->volume->lock);
    return rc ? rc : (long)len;
}

static long write_file(VfsNode* n, UINT64 pos, const void* buf, UINT64 len) {
    return write_at(n,pos,buf,len,0);
}

static long append_file(VfsNode* n, const void* buf, UINT64 len, UINT64* end) {
    return write_at(n,0,buf,len,end);
}

static int resize(VfsNode* n, UINT64 size) {
    return (int)write_at(n,size,0,0,0);
}

static const VfsOps dir_ops = {
    .lookup = lookup, .create = create, .unlink = remove_entry,
    .rename_file = rename_file, .readdir = list, .release = release
};
static const VfsOps file_ops = {
    .read = read_file, .stat = file_stat, .write = write_file,
    .append = append_file, .truncate = resize, .release = release
};
static const VfsOps read_ops = {
    .read = read_file, .stat = file_stat, .release = release
};

int fat32_mount(VfsNode* partition, int read_only, VfsNode** root) {
    FatVolume* v = kzalloc(sizeof(*v));
    if (!v) return VFS_ERR_NOMEM;
    mutex_init(&v->lock);
    v->device = partition;
    v->read_only = read_only || !partition->ops->write;
    int rc = fat_load(v);
    if (rc) {
        kfree(v->fat);
        kfree(v);
        return rc;
    }
    v->root.volume = v;
    vfs_node_init(&v->root.node,inode(v,0),VFS_NODE_DIR,
                  v->read_only ? 0555 : 0755,&dir_ops,&v->root);
    *root = &v->root.node;
    return 0;
}

int fat32_busy(VfsNode* root) {
    FatVolume* v = ((FatNode*)root->fs_data)->volume;
    mutex_lock(&v->lock);
    int busy = root->refcount > 1 || v->handles != 0;
    mutex_unlock(&v->lock);
    return busy;
}

void fat32_info(VfsNode* root, SysFsInfo* out) {
    FatVolume* v = ((FatNode*)root->fs_data)->volume;
    mutex_lock(&v->lock);
    out->bytes = (UINT64)(v->limit-2)*v->spc*512;
    out->free_bytes = (UINT64)v->free_count*v->spc*512;
    out->read_only = v->read_only || v->failed;
    mutex_unlock(&v->lock);
}

const VolumeDriver fat32_driver = {
    .kind = SYS_FS_FAT32, .fold_case = 1, .mount = fat32_mount,
    .busy = fat32_busy, .sync = fat32_sync, .info = fat32_info
};
