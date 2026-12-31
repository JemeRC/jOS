#include <fs/ext2/internal.h>

typedef struct {
    VfsNode node;
    ExtVolume* volume;
    ExtInode inode;
    // At most one sequential directory cursor per node. A seek or an
    // independent reader simply restarts the scan from the beginning.
    UINT64 next_index, next_offset;
} ExtNode;

static const VfsOps dir_ops, file_ops;

static UINT64 inode_id(ExtVolume* v, UINT32 ino) {
    return (v->part->ino << 40) | ino;
}

static int new_node(ExtVolume* v, UINT32 ino, const ExtInode* inode, VfsNode** out) {
    ExtNode* h = kzalloc(sizeof(*h));
    if (!h) return VFS_ERR_NOMEM;
    h->volume = v;
    h->inode = *inode;
    vfs_node_init(&h->node,inode_id(v,ino),inode->type,inode->mode,
                  inode->type == VFS_NODE_DIR ? &dir_ops : &file_ops,h);
    h->node.size = inode->size;
    v->open_nodes++;
    *out = &h->node;
    return 0;
}

static void release(VfsNode* node) {
    ExtNode* h = node->fs_data;
    ExtVolume* v = h->volume;
    mutex_lock(&v->lock);
    int last = !--v->open_nodes;
    mutex_unlock(&v->lock);
    kfree(h);
    if (last) {
        kfree(v->group);
        kfree(v);
    }
}

static long read_file(VfsNode* node, UINT64 offset, void* buf, UINT64 n) {
    ExtNode* h = node->fs_data;
    mutex_lock(&h->volume->lock);
    long rc = ext_read(h->volume,&h->inode,offset,buf,n);
    mutex_unlock(&h->volume->lock);
    return rc;
}

// The same decoder serves lookup and enumeration. Never expose a truncated
// name or turn a symlink, socket or hardware inode into a regular file.
static int scan(ExtNode* dir, const char* name, VfsNode** out, UINT64 index, VfsDirent* ent) {
    ExtVolume* v = dir->volume;
    UINT64 pos = 0, visible = 0;
    if (!name && index == dir->next_index) {
        pos = dir->next_offset;
        visible = index;
    }
    while (pos < dir->inode.size) {
        UINT64 base = pos - pos%v->block_size;
        if (ext_read(v,&dir->inode,base,v->directory,v->block_size) != v->block_size)
            return VFS_ERR_IO;
        UINT32 at = (UINT32)(pos-base);
        while (at < v->block_size) {
            if (v->block_size-at < 8) return VFS_ERR_IO;
            const UINT8* e = v->directory + at;
            UINT32 ino = ext32(e), len = ext16(e+4);
            UINT32 n = v->filetype ? e[6] : ext16(e+6);
            if (len < 8 || len%4 || len > v->block_size-at) return VFS_ERR_IO;
            at += len;
            if (!ino) continue;
            if (ino > v->inodes || !n || n > 255 || n > len-8) return VFS_ERR_IO;
            const UINT8* text = e+8;
            for (UINT32 i = 0; i < n; ++i)
                if (!text[i] || text[i] == '/') return VFS_ERR_IO;
            if (n > VFS_NAME_MAX || (n == 1 && text[0] == '.') ||
                (n == 2 && text[0] == '.' && text[1] == '.')) continue;
            if (name && (strlen(name) != n || memcmp(name,text,n))) continue;
            ExtInode inode;
            int rc = ext_inode(v,ino,&inode);
            if (rc == VFS_ERR_NOSYS && !name) continue;
            if (rc) return rc;
            if (name) return new_node(v,ino,&inode,out);
            if (visible++ != index) continue;
            dir->next_index = visible;
            dir->next_offset = base+at;
            ent->ino = inode_id(v,ino);
            ent->type = inode.type;
            ent->size = inode.size;
            memcpy(ent->name,text,n);
            ent->name[n] = 0;
            return 1;
        }
        pos = base+v->block_size;
    }
    return name ? VFS_ERR_NOENT : 0;
}

static int lookup(VfsNode* node, const char* name, VfsNode** out) {
    ExtNode* dir = node->fs_data;
    mutex_lock(&dir->volume->lock);
    int rc = scan(dir,name,out,0,0);
    mutex_unlock(&dir->volume->lock);
    return rc;
}

static int list(VfsNode* node, UINT64 index, VfsDirent* ent) {
    ExtNode* dir = node->fs_data;
    mutex_lock(&dir->volume->lock);
    int rc = scan(dir,0,0,index,ent);
    mutex_unlock(&dir->volume->lock);
    return rc;
}

static const VfsOps dir_ops = {
    .lookup = lookup, .readdir = list, .release = release, .read_only = 1
};
static const VfsOps file_ops = { .read = read_file, .release = release };

static int mount_ext2(VfsNode* part, int read_only, VfsNode** root) {
    (void)read_only;  // Even a writable backend has no write path here.
    ExtVolume* v = kzalloc(sizeof(*v));
    if (!v) return VFS_ERR_NOMEM;
    mutex_init(&v->lock);
    v->part = part;
    ExtInode inode;
    int rc = ext_geometry(v);
    if (!rc) rc = ext_inode(v,2,&inode);
    if (!rc && inode.type != VFS_NODE_DIR) rc = VFS_ERR_IO;
    if (!rc) rc = new_node(v,2,&inode,root);
    if (rc) {
        kfree(v->group);
        kfree(v);
    }
    return rc;
}

static int busy(VfsNode* root) {
    ExtVolume* v = ((ExtNode*)root->fs_data)->volume;
    mutex_lock(&v->lock);
    int in_use = root->refcount > 1 || v->open_nodes > 1;
    mutex_unlock(&v->lock);
    return in_use;
}

static void info(VfsNode* root, SysFsInfo* out) {
    ExtVolume* v = ((ExtNode*)root->fs_data)->volume;
    out->bytes = (UINT64)v->blocks*v->block_size;
    out->free_bytes = (UINT64)v->free_blocks*v->block_size;
    out->read_only = 1;
}

const VolumeDriver ext2_driver = {
    .kind = SYS_FS_EXT2, .mount = mount_ext2, .busy = busy, .info = info
};
