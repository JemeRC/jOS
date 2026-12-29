// File: ./src/kernel/fs/tmpfs.c
// ==============================================================================
// jOS In-Memory Temporary Filesystem (tmpfs) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Stores directories as linked lists of child TmpfsNodes and files
//              as dynamically grown heap buffers with zero-filled sparse gaps.
// ==============================================================================

#include <fs/tmpfs.h>
#include <mm/kheap.h>
#include <lib/panic.h>

typedef struct TmpfsNode {
    VfsNode           vnode;
    char              name[VFS_NAME_MAX + 1U];
    int               unlinked;

    // File storage (type == VFS_NODE_FILE).
    UINT8*            data;
    UINT64            cap;

    // Directory linkage (type == VFS_NODE_DIR).
    struct TmpfsNode* children;
    struct TmpfsNode* next_sibling;
} TmpfsNode;

static Mutex  g_tmpfs_lock;
static int    g_tmpfs_lock_init = 0;
static UINT64 g_next_ino        = 1ULL;


// ==============================================================================
// 0. LOCAL HELPERS
// ==============================================================================

static void tmpfs_ensure_init(void) {
    if (!g_tmpfs_lock_init) {
        mutex_init(&g_tmpfs_lock);
        g_tmpfs_lock_init = 1;
    }
}

static int tmpfs_str_eq(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int tmpfs_str_copy(char* dst, UINT64 dst_size, const char* src) {
    UINT64 i = 0ULL;
    while (src[i] != '\0') {
        if (i + 1ULL >= dst_size) return 0;
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return 1;
}

static void tmpfs_bytes_copy(UINT8* dst, const UINT8* src, UINT64 n) {
    for (UINT64 i = 0ULL; i < n; i++) {
        dst[i] = src[i];
    }
}

static void tmpfs_bytes_zero(UINT8* dst, UINT64 n) {
    for (UINT64 i = 0ULL; i < n; i++) {
        dst[i] = 0U;
    }
}

static int tmpfs_ensure_capacity_locked(TmpfsNode* tn, UINT64 needed) {
    if (needed <= tn->cap) return VFS_OK;
    if (needed > TMPFS_MAX_FILE_SIZE) return VFS_ERR_FBIG;

    UINT64 new_cap = (tn->cap == 0ULL) ? 256ULL : tn->cap;
    while (new_cap < needed) {
        if (new_cap > (TMPFS_MAX_FILE_SIZE / 2ULL)) {
            new_cap = TMPFS_MAX_FILE_SIZE;
            break;
        }
        new_cap *= 2ULL;
    }

    UINT8* new_buf = (UINT8*)kmalloc(new_cap);
    if (!new_buf) return VFS_ERR_NOMEM;

    if (tn->data && tn->vnode.size > 0ULL) {
        tmpfs_bytes_copy(new_buf, tn->data, tn->vnode.size);
    }
    if (tn->data) {
        kfree(tn->data);
    }
    tn->data = new_buf;
    tn->cap  = new_cap;
    return VFS_OK;
}


// ==============================================================================
// 1. VFS OPERATIONS
// ==============================================================================

static long tmpfs_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    TmpfsNode* tn = (TmpfsNode*)node->fs_data;
    if (!tn || node->type != VFS_NODE_FILE) return VFS_ERR_ISDIR;

    mutex_lock(&g_tmpfs_lock);
    if (offset >= node->size) {
        mutex_unlock(&g_tmpfs_lock);
        return 0L;
    }

    UINT64 avail   = node->size - offset;
    UINT64 to_read = (len < avail) ? len : avail;
    tmpfs_bytes_copy((UINT8*)buf, tn->data + offset, to_read);
    mutex_unlock(&g_tmpfs_lock);
    return (long)to_read;
}

static long tmpfs_write_common(VfsNode* node, UINT64 offset, const void* buf,
                               UINT64 len, UINT64* append_end) {
    TmpfsNode* tn = (TmpfsNode*)node->fs_data;
    if (!tn || node->type != VFS_NODE_FILE) return VFS_ERR_ISDIR;
    mutex_lock(&g_tmpfs_lock);
    if (append_end) offset = node->size;
    if (offset > TMPFS_MAX_FILE_SIZE || len > (TMPFS_MAX_FILE_SIZE - offset)) {
        mutex_unlock(&g_tmpfs_lock);
        return VFS_ERR_FBIG;
    }

    UINT64 end = offset + len;

    int rc = tmpfs_ensure_capacity_locked(tn, end);
    if (rc != VFS_OK) {
        mutex_unlock(&g_tmpfs_lock);
        return rc;
    }

    if (offset > node->size) {
        tmpfs_bytes_zero(tn->data + node->size, offset - node->size);
    }
    tmpfs_bytes_copy(tn->data + offset, (const UINT8*)buf, len);
    if (end > node->size) {
        node->size = end;
    }
    if (append_end) *append_end = end;
    mutex_unlock(&g_tmpfs_lock);
    return (long)len;
}

static long tmpfs_write(VfsNode* node, UINT64 off, const void* buf, UINT64 len) {
    return tmpfs_write_common(node, off, buf, len, 0);
}

static long tmpfs_append(VfsNode* node, const void* buf, UINT64 len, UINT64* end) {
    return tmpfs_write_common(node, 0, buf, len, end);
}

static int tmpfs_truncate(VfsNode* node, UINT64 new_size) {
    TmpfsNode* tn = (TmpfsNode*)node->fs_data;
    if (!tn || node->type != VFS_NODE_FILE) return VFS_ERR_ISDIR;
    if (new_size > TMPFS_MAX_FILE_SIZE) return VFS_ERR_FBIG;

    mutex_lock(&g_tmpfs_lock);
    if (new_size == 0ULL) {
        if (tn->data) {
            kfree(tn->data);
            tn->data = 0;
            tn->cap  = 0ULL;
        }
        node->size = 0ULL;
    } else if (new_size > node->size) {
        int rc = tmpfs_ensure_capacity_locked(tn, new_size);
        if (rc != VFS_OK) {
            mutex_unlock(&g_tmpfs_lock);
            return rc;
        }
        tmpfs_bytes_zero(tn->data + node->size, new_size - node->size);
        node->size = new_size;
    } else {
        node->size = new_size;
    }
    mutex_unlock(&g_tmpfs_lock);
    return VFS_OK;
}

static int tmpfs_stat(VfsNode* node, VfsStat* out) {
    mutex_lock(&g_tmpfs_lock);
    out->ino  = node->ino;
    out->type = node->type;
    out->size = node->size;
    out->mode = node->mode;
    mutex_unlock(&g_tmpfs_lock);
    return VFS_OK;
}

static int tmpfs_lookup(VfsNode* dir, const char* name, VfsNode** out) {
    TmpfsNode* dtn = (TmpfsNode*)dir->fs_data;
    if (!dtn || dir->type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;

    mutex_lock(&g_tmpfs_lock);
    for (TmpfsNode* c = dtn->children; c != 0; c = c->next_sibling) {
        if (tmpfs_str_eq(c->name, name)) {
            vfs_node_ref(&c->vnode);
            *out = &c->vnode;
            mutex_unlock(&g_tmpfs_lock);
            return VFS_OK;
        }
    }
    mutex_unlock(&g_tmpfs_lock);
    return VFS_ERR_NOENT;
}

static const VfsOps g_tmpfs_ops;

static int tmpfs_create(VfsNode* dir, const char* name, VfsNodeType type, VfsNode** out) {
    TmpfsNode* dtn = (TmpfsNode*)dir->fs_data;
    if (!dtn || dir->type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;
    if (type != VFS_NODE_FILE && type != VFS_NODE_DIR) return VFS_ERR_INVAL;

    mutex_lock(&g_tmpfs_lock);
    if (dtn->unlinked) {
        mutex_unlock(&g_tmpfs_lock);
        return VFS_ERR_NOENT;
    }
    for (TmpfsNode* c = dtn->children; c != 0; c = c->next_sibling) {
        if (tmpfs_str_eq(c->name, name)) {
            mutex_unlock(&g_tmpfs_lock);
            return VFS_ERR_EXIST;
        }
    }

    TmpfsNode* child = (TmpfsNode*)kmalloc(sizeof(TmpfsNode));
    if (!child) {
        mutex_unlock(&g_tmpfs_lock);
        return VFS_ERR_NOMEM;
    }

    UINT64 ino = g_next_ino++;
    UINT32 mode = (type == VFS_NODE_DIR) ? 0755U : 0644U;
    vfs_node_init(&child->vnode, ino, type, mode, &g_tmpfs_ops, child);
    tmpfs_str_copy(child->name, sizeof(child->name), name);
    child->unlinked     = 0;
    child->data         = 0;
    child->cap          = 0ULL;
    child->children     = 0;
    child->next_sibling = dtn->children;
    dtn->children       = child;

    if (out) {
        vfs_node_ref(&child->vnode);
        *out = &child->vnode;
    }
    mutex_unlock(&g_tmpfs_lock);
    return VFS_OK;
}

static int tmpfs_rename_file(VfsNode* from, const char* old_name,
                             VfsNode* to, const char* new_name) {
    TmpfsNode* src = from->fs_data;
    TmpfsNode* dst = to->fs_data;
    mutex_lock(&g_tmpfs_lock);
    TmpfsNode** link = &src->children;
    while (*link && !tmpfs_str_eq((*link)->name, old_name))
        link = &(*link)->next_sibling;

    TmpfsNode* file = *link;
    int rc = VFS_OK;
    if (!file) rc = VFS_ERR_NOENT;
    else if (file->vnode.type != VFS_NODE_FILE) rc = VFS_ERR_ISDIR;
    else {
        for (TmpfsNode* n = dst->children; n; n = n->next_sibling) {
            if (tmpfs_str_eq(n->name, new_name)) {
                rc = VFS_ERR_EXIST;
                break;
            }
        }
        if (rc == VFS_OK) {
            *link = file->next_sibling;
            tmpfs_str_copy(file->name, sizeof(file->name), new_name);
            file->next_sibling = dst->children;
            dst->children = file;
        }
    }
    mutex_unlock(&g_tmpfs_lock);
    return rc;
}

static int tmpfs_unlink(VfsNode* dir, const char* name) {
    TmpfsNode* dtn = (TmpfsNode*)dir->fs_data;
    if (!dtn || dir->type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;

    TmpfsNode* victim = 0;

    mutex_lock(&g_tmpfs_lock);
    TmpfsNode** link = &dtn->children;
    while (*link != 0) {
        if (tmpfs_str_eq((*link)->name, name)) {
            victim = *link;
            if (victim->vnode.type == VFS_NODE_DIR && victim->children != 0) {
                mutex_unlock(&g_tmpfs_lock);
                return VFS_ERR_NOTEMPTY;
            }
            *link                = victim->next_sibling;
            victim->next_sibling = 0;
            victim->unlinked     = 1;
            break;
        }
        link = &(*link)->next_sibling;
    }
    mutex_unlock(&g_tmpfs_lock);

    if (!victim) return VFS_ERR_NOENT;

    // Release the directory's reference outside g_tmpfs_lock so release() can
    // run cleanly even if this was the last reference.
    vfs_node_unref(&victim->vnode);
    return VFS_OK;
}

static int tmpfs_readdir(VfsNode* dir, UINT64 index, VfsDirent* out) {
    TmpfsNode* dtn = (TmpfsNode*)dir->fs_data;
    if (!dtn || dir->type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;

    mutex_lock(&g_tmpfs_lock);
    UINT64 cur = 0ULL;
    for (TmpfsNode* c = dtn->children; c != 0; c = c->next_sibling) {
        if (cur == index) {
            out->ino  = c->vnode.ino;
            out->type = c->vnode.type;
            out->size = c->vnode.size;
            tmpfs_str_copy(out->name, sizeof(out->name), c->name);
            mutex_unlock(&g_tmpfs_lock);
            return 1;
        }
        cur++;
    }
    mutex_unlock(&g_tmpfs_lock);
    return 0;
}

static void tmpfs_release(VfsNode* node) {
    TmpfsNode* tn = (TmpfsNode*)node->fs_data;
    if (!tn) return;
    if (tn->children != 0) {
        PANIC("TMPFS: releasing non-empty directory inode %llu",
              (unsigned long long)node->ino);
    }
    if (tn->data) {
        kfree(tn->data);
        tn->data = 0;
    }
    kfree(tn);
}

static const VfsOps g_tmpfs_ops = {
    .read     = tmpfs_read,
    .write    = tmpfs_write,
    .append   = tmpfs_append,
    .truncate = tmpfs_truncate,
    .stat     = tmpfs_stat,
    .lookup   = tmpfs_lookup,
    .create   = tmpfs_create,
    .unlink   = tmpfs_unlink,
    .rename_file = tmpfs_rename_file,
    .readdir  = tmpfs_readdir,
    .release  = tmpfs_release
};

VfsNode* tmpfs_create_root(void) {
    tmpfs_ensure_init();

    TmpfsNode* root = (TmpfsNode*)kmalloc(sizeof(TmpfsNode));
    if (!root) return 0;

    mutex_lock(&g_tmpfs_lock);
    UINT64 ino = g_next_ino++;
    mutex_unlock(&g_tmpfs_lock);

    vfs_node_init(&root->vnode, ino, VFS_NODE_DIR, 0755U, &g_tmpfs_ops, root);
    root->name[0]      = '\0';
    root->unlinked     = 0;
    root->data         = 0;
    root->cap          = 0ULL;
    root->children     = 0;
    root->next_sibling = 0;
    return &root->vnode;
}
