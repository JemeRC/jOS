// File: ./src/kernel/fs/vfs.c
// ==============================================================================
// jOS Virtual File System (VFS) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Implements canonical path normalization ('.', '..', duplicate
//              slashes), longest-prefix mount resolution with segment boundary
//              checks, reference-counted node traversal, and VfsFile operations.
// Note:        Lock order (for future SMP):
//                g_vfs_lock -> fs_lock (e.g. tmpfs) -> kheap -> vmm -> pmm
//                file->lock -> fs_lock (e.g. tmpfs) -> kheap -> vmm -> pmm
// ==============================================================================

#include <fs/vfs.h>
#include <fs/volume.h>
#include <fs/block_nodes.h>
#include <lib/string.h>
#include <sched/task.h>
#include <arch/cpu.h>
#include <mm/kheap.h>
#include <lib/kprintf.h>
#include <lib/panic.h>

#define VFS_INT64_MAX 0x7FFFFFFFFFFFFFFFLL

typedef struct {
    int      used;
    char     path[VFS_PATH_MAX];
    UINT64   path_len;
    VfsNode* root;
    const VolumeDriver* driver;
    char device[16];          // Empty for virtual mounts
} VfsMount;

static Mutex    g_vfs_lock;
static VfsMount g_mounts[VFS_MAX_MOUNTS];
static int      g_vfs_ready = 0;
static int      g_fold_root;


// ==============================================================================
// 0. LOCAL FREESTANDING STRING HELPERS
// ==============================================================================

static UINT64 vfs_str_len(const char* s) {
    UINT64 n = 0ULL;
    while (s[n] != '\0') n++;
    return n;
}

static int vfs_str_eq(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static int vfs_str_copy(char* dst, UINT64 dst_size, const char* src) {
    UINT64 i = 0ULL;
    while (src[i] != '\0') {
        if (i + 1ULL >= dst_size) return 0;
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return 1;
}


// ==============================================================================
// 1. INITIALIZATION & NODE REFCOUNTING
// ==============================================================================

void vfs_init(void) {
    mutex_init(&g_vfs_lock);
    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        g_mounts[i].used     = 0;
        g_mounts[i].path[0]  = '\0';
        g_mounts[i].path_len = 0ULL;
        g_mounts[i].root     = 0;
        g_mounts[i].driver   = 0;
        g_mounts[i].device[0] = 0;
    }
    g_fold_root = 0;
    g_vfs_ready = 1;
    boot_trace("[OK] VFS initialized (max_mounts=%u, path_max=%u, name_max=%u)\n",
            VFS_MAX_MOUNTS, VFS_PATH_MAX, VFS_NAME_MAX);
}

void vfs_node_init(VfsNode* node, UINT64 ino, VfsNodeType type,
                   UINT32 mode, const VfsOps* ops, void* fs_data) {
    if (!node) return;
    node->ino      = ino;
    node->type     = type;
    node->size     = 0ULL;
    node->mode     = mode;
    node->refcount = 1U;
    node->ops      = ops;
    node->fs_data  = fs_data;
}

void vfs_node_ref(VfsNode* node) {
    if (!node) return;
    UINT64 flags = arch_irq_save();
    if (node->refcount == 0xFFFFFFFFU) {
        PANIC("VFS: refcount overflow on inode %llu", (unsigned long long)node->ino);
    }
    node->refcount++;
    arch_irq_restore(flags);
}

void vfs_node_unref(VfsNode* node) {
    if (!node) return;
    UINT64 flags = arch_irq_save();
    if (node->refcount == 0U) {
        PANIC("VFS: refcount underflow on inode %llu", (unsigned long long)node->ino);
    }
    node->refcount--;
    UINT32 remaining = node->refcount;
    arch_irq_restore(flags);

    if (remaining == 0U && node->ops && node->ops->release) {
        node->ops->release(node);
    }
}


// ==============================================================================
// 2. PATH NORMALIZATION AND MOUNT RESOLUTION
// ==============================================================================

static void path_pop_segment(char* out, UINT64* io_len) {
    UINT64 len = *io_len;
    while (len > 0ULL && out[len - 1ULL] != '/') {
        len--;
    }
    if (len > 0ULL && out[len - 1ULL] == '/') {
        len--;
    }
    out[len] = '\0';
    *io_len  = len;
}

static int path_append_segments(const char* src, char* out,
                                UINT64 out_size, UINT64* io_len) {
    const char* p = src;
    while (*p != '\0') {
        while (*p == '/') p++;
        if (*p == '\0') break;

        const char* seg = p;
        while (*p != '\0' && *p != '/') p++;
        UINT64 seg_len = (UINT64)(p - seg);

        if (seg_len == 1ULL && seg[0] == '.') {
            continue;
        }
        if (seg_len == 2ULL && seg[0] == '.' && seg[1] == '.') {
            path_pop_segment(out, io_len);
            continue;
        }
        if (seg_len > VFS_NAME_MAX) {
            return VFS_ERR_NAMETOOLONG;
        }
        if ((*io_len + 1ULL + seg_len) >= out_size) {
            return VFS_ERR_NAMETOOLONG;
        }

        out[(*io_len)++] = '/';
        for (UINT64 i = 0ULL; i < seg_len; i++) {
            out[(*io_len)++] = seg[i];
        }
        out[*io_len] = '\0';
    }
    return VFS_OK;
}

int vfs_normalize_path_from(const char* cwd, const char* path,
                            char* out, UINT64 out_size) {
    if (!path || path[0] == '\0' || !out || out_size < 2ULL) {
        return VFS_ERR_INVAL;
    }

    UINT64 len = 0ULL;
    out[0] = '\0';

    if (path[0] != '/' && cwd && cwd[0] != '\0') {
        if (cwd[0] != '/') return VFS_ERR_INVAL;
        int rc = path_append_segments(cwd, out, out_size, &len);
        if (rc != VFS_OK) return rc;
    }

    int rc = path_append_segments(path, out, out_size, &len);
    if (rc != VFS_OK) return rc;

    if (len == 0ULL) {
        out[0] = '/';
        out[1] = '\0';
    }
    return VFS_OK;
}

static int path_split_parent(const char* norm, char* parent_out,
                             UINT64 parent_size, char* leaf_out,
                             UINT64 leaf_size) {
    if (norm[0] == '/' && norm[1] == '\0') {
        return VFS_ERR_INVAL;
    }

    UINT64 len = vfs_str_len(norm);
    UINT64 last_slash = 0ULL;
    for (UINT64 i = 0ULL; i < len; i++) {
        if (norm[i] == '/') last_slash = i;
    }

    const char* leaf = norm + last_slash + 1ULL;
    UINT64 leaf_len  = len - last_slash - 1ULL;
    if (leaf_len == 0ULL || leaf_len > VFS_NAME_MAX || leaf_len + 1ULL > leaf_size) {
        return VFS_ERR_NAMETOOLONG;
    }
    for (UINT64 i = 0ULL; i < leaf_len; i++) {
        leaf_out[i] = leaf[i];
    }
    leaf_out[leaf_len] = '\0';

    if (last_slash == 0ULL) {
        if (parent_size < 2ULL) return VFS_ERR_NAMETOOLONG;
        parent_out[0] = '/';
        parent_out[1] = '\0';
        return VFS_OK;
    }

    if (last_slash + 1ULL > parent_size) {
        return VFS_ERR_NAMETOOLONG;
    }
    for (UINT64 i = 0ULL; i < last_slash; i++) {
        parent_out[i] = norm[i];
    }
    parent_out[last_slash] = '\0';
    return VFS_OK;
}

// Mount points in a FAT root inherit its ASCII case folding. A different
// spelling of /tmp or /dev must never expose the directory underneath.
static char mount_char(char c) {
    return g_fold_root && c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c;
}

static int same_mount(const VfsMount* m, const char* path) {
    for (UINT64 i = 0; i < m->path_len; ++i)
        if (mount_char(path[i]) != mount_char(m->path[i])) return 0;
    return !path[m->path_len];
}

static int mount_matches(const VfsMount* m, const char* norm) {
    if (m->path_len == 1ULL && m->path[0] == '/') {
        return (norm[0] == '/');
    }
    for (UINT64 i = 0ULL; i < m->path_len; i++) {
        if (mount_char(norm[i]) != mount_char(m->path[i])) return 0;
    }
    return (norm[m->path_len] == '\0' || norm[m->path_len] == '/');
}

// Caller holds g_vfs_lock. Returns the best-matching mount point and relative tail.
static const VfsMount* find_mount_locked(const char* norm, const char** out_rel) {
    const VfsMount* best     = 0;
    UINT64          best_len = 0ULL;

    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mounts[i].used || !g_mounts[i].root) continue;
        if (mount_matches(&g_mounts[i], norm) && g_mounts[i].path_len >= best_len) {
            best     = &g_mounts[i];
            best_len = g_mounts[i].path_len;
        }
    }

    if (!best) return 0;

    const char* rel = norm + best_len;
    while (*rel == '/') rel++;
    *out_rel = rel;
    return best;
}

// Caller holds g_vfs_lock. On VFS_OK, returns *out with +1 refcount.
static int vfs_resolve_node_locked(const char* norm, VfsNode** out) {
    const char* rel = 0;
    const VfsMount* m = find_mount_locked(norm, &rel);
    if (!m) {
        return VFS_ERR_NOENT;
    }

    VfsNode* cur = m->root;
    vfs_node_ref(cur);

    char comp[VFS_NAME_MAX + 1U];
    const char* p = rel;
    while (*p != '\0') {
        while (*p == '/') p++;
        if (*p == '\0') break;

        UINT64 clen = 0ULL;
        while (*p != '\0' && *p != '/') {
            if (clen >= VFS_NAME_MAX) {
                vfs_node_unref(cur);
                return VFS_ERR_NAMETOOLONG;
            }
            comp[clen++] = *p++;
        }
        comp[clen] = '\0';

        if (cur->type != VFS_NODE_DIR) {
            vfs_node_unref(cur);
            return VFS_ERR_NOTDIR;
        }
        if (!cur->ops || !cur->ops->lookup) {
            vfs_node_unref(cur);
            return VFS_ERR_NOSYS;
        }

        VfsNode* next = 0;
        int rc = cur->ops->lookup(cur, comp, &next);
        vfs_node_unref(cur);
        if (rc != VFS_OK) {
            return rc;
        }
        cur = next;
    }

    *out = cur;
    return VFS_OK;
}

static int node_fill_stat(VfsNode* node, VfsStat* out) {
    if (!node || !out) return VFS_ERR_INVAL;
    if (node->ops && node->ops->stat) {
        return node->ops->stat(node, out);
    }
    out->ino  = node->ino;
    out->type = node->type;
    out->size = node->size;
    out->mode = node->mode;
    return VFS_OK;
}


// ==============================================================================
// 3. MOUNT MANAGEMENT
// ==============================================================================

size_t vfs_mount_snapshot_locked(char* buf, size_t capacity) {
    size_t used = kformat(buf, capacity, "SOURCE PATH\n");
    for (UINT32 i = 0; i < VFS_MAX_MOUNTS; ++i) {
        const VfsMount* m = &g_mounts[i];
        if (!m->used) continue;
        used += kformat(buf + used, capacity - used, "%s%s %s\n",
                        m->driver ? "/dev/" : "virtual", m->device, m->path);
    }
    return used;
}

int vfs_mount(const char* path, VfsNode* root) {
    if (!g_vfs_ready || !root) return VFS_ERR_INVAL;

    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0, path, norm, sizeof(norm));
    if (rc != VFS_OK) return rc;

    mutex_lock(&g_vfs_lock);

    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        if (g_mounts[i].used && same_mount(&g_mounts[i],norm)) {
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_EXIST;
        }
    }

    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mounts[i].used) {
            vfs_str_copy(g_mounts[i].path, sizeof(g_mounts[i].path), norm);
            g_mounts[i].path_len = vfs_str_len(norm);
            g_mounts[i].root     = root;
            g_mounts[i].used     = 1;
            mutex_unlock(&g_vfs_lock);
            return VFS_OK;
        }
    }

    mutex_unlock(&g_vfs_lock);
    return VFS_ERR_NOMEM;
}

// Called only by the boot task before the first mount is published.
// Never guess a root from its device number or from a FAT signature.
int vfs_mount_root(void) {
    const char* name;
    int rc = block_root(&name);
    if (rc <= 0) return rc;
    VfsNode* part = block_volume(name);
    if (!part) return VFS_ERR_NOENT;
    VfsNode* root = 0;
    rc = fat32_driver.mount(part,0,&root);
    if (rc) return rc;
    mutex_lock(&g_vfs_lock);
    VfsMount* m = &g_mounts[0];
    if (m->used) {
        mutex_unlock(&g_vfs_lock);
        vfs_node_unref(root);
        return VFS_ERR_BUSY;
    }
    vfs_str_copy(m->path,sizeof(m->path),"/");
    vfs_str_copy(m->device,sizeof(m->device),name);
    m->root = root;
    m->path_len = 1;
    m->driver = &fat32_driver;
    m->used = 1;
    g_fold_root = m->driver->fold_case;
    mutex_unlock(&g_vfs_lock);
    return 1;
}

static int mount_partition(const char* device, const char* path, int read_only,
                           const VolumeDriver* driver);

int vfs_mount_home(void) {
    const char* name;
    int rc = block_home(&name);
    if (rc <= 0) return rc;
    char path[5 + sizeof(((SysFsInfo*)0)->device)];
    kformat(path,sizeof(path),"/dev/%s",name);
    rc = vfs_mkdir("/home");
    if (rc) return rc;
    rc = mount_partition(path,"/home",0,&fat32_driver);
    if (rc) {
        // Do not silently leave a volatile substitute at the same path.
        vfs_unlink("/home");
        return rc;
    }
    return 1;
}

int vfs_mount_disk(const char* device, const char* path, int read_only) {
    return mount_partition(device,path,read_only,0);
}

static int mount_partition(const char* device, const char* path, int read_only,
                           const VolumeDriver* driver) {
    if (!device || strncmp(device,"/dev/",5) || !path ||
        (read_only != 0 && read_only != 1)) return VFS_ERR_INVAL;
    VfsNode* part = block_volume(device+5);
    if (!part) return VFS_ERR_NOENT;
    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0,path,norm,sizeof(norm));
    if (rc) return rc;
    mutex_lock(&g_vfs_lock);
    VfsMount* free_slot = 0;
    const char* tail;
    const VfsMount* parent = find_mount_locked(norm,&tail);
    if (!parent || parent->path_len != 1 || !*tail || task_cwd_under(norm,g_fold_root ? 1 : 0))
        rc = VFS_ERR_BUSY;
    for (UINT32 i = 0; i < VFS_MAX_MOUNTS; i++) {
        VfsMount* m = &g_mounts[i];
        if (!m->used) free_slot = m;
        else if (vfs_str_eq(m->device,device+5)) rc = VFS_ERR_BUSY;
    }
    if (!rc && !free_slot) rc = VFS_ERR_NOMEM;
    VfsNode* dir = 0;
    if (!rc) rc = vfs_resolve_node_locked(norm,&dir);
    if (!rc) {
        if (dir->type != VFS_NODE_DIR || !dir->ops->readdir) rc = VFS_ERR_NOTDIR;
        else {
            VfsDirent first;
            rc = dir->ops->readdir(dir,0,&first);
            if (rc > 0) rc = VFS_ERR_NOTEMPTY;
        }
        vfs_node_unref(dir);
    }
    VfsNode* root = 0;
    if (!rc && !driver) rc = volume_detect(part,&driver);
    if (!rc) rc = driver->mount(part,read_only,&root);
    if (!rc) {
        vfs_str_copy(free_slot->path,sizeof(free_slot->path),norm);
        vfs_str_copy(free_slot->device,sizeof(free_slot->device),device+5);
        free_slot->path_len = vfs_str_len(norm);
        free_slot->root = root;
        free_slot->driver = driver;
        free_slot->used = 1;
    }
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_umount(const char* path) {
    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0,path,norm,sizeof(norm));
    if (rc) return rc;
    mutex_lock(&g_vfs_lock);
    rc = VFS_ERR_INVAL;
    for (UINT32 i = 0; i < VFS_MAX_MOUNTS; ++i) {
        VfsMount* m = &g_mounts[i];
        if (!m->used || !same_mount(m,norm)) continue;
        if (m->path_len == 1 || !m->driver) rc = VFS_ERR_ACCESS;
        else if (task_cwd_under(norm,g_fold_root ? 1 : 0) || m->driver->busy(m->root)) rc = VFS_ERR_BUSY;
        else {
            // A failed device is detached too. Report the failed sync.
            rc = m->driver->sync ? m->driver->sync(m->root) : 0;
            vfs_node_unref(m->root);
            *m = (VfsMount){0};
        }
        break;
    }
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_sync(void) {
    int rc = 0;
    mutex_lock(&g_vfs_lock);
    for (UINT32 i = 0; i < VFS_MAX_MOUNTS; ++i) {
        VfsMount* m = &g_mounts[i];
        if (m->used && m->driver && m->driver->sync && m->driver->sync(m->root))
            rc = VFS_ERR_IO;
    }
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_fsinfo(UINT64 index, SysFsInfo* out) {
    mutex_lock(&g_vfs_lock);
    int found = 0;
    for (UINT32 i = 0; i < VFS_MAX_MOUNTS; ++i) {
        VfsMount* m = &g_mounts[i];
        if (!m->used || !m->driver) continue;
        if (index) { --index; continue; }
        memset(out,0,sizeof(*out));
        vfs_str_copy(out->device,sizeof(out->device),m->device);
        vfs_str_copy(out->path,sizeof(out->path),m->path);
        out->kind = m->driver->kind;
        m->driver->info(m->root,out);
        found = 1;
        break;
    }
    mutex_unlock(&g_vfs_lock);
    return found;
}

void vfs_dump_mounts(void) {
    if (!g_vfs_ready) return;

    char   paths[VFS_MAX_MOUNTS][VFS_PATH_MAX];
    UINT64 inos[VFS_MAX_MOUNTS];
    UINT32 count = 0U;

    mutex_lock(&g_vfs_lock);
    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        if (!g_mounts[i].used) continue;
        vfs_str_copy(paths[count], sizeof(paths[count]), g_mounts[i].path);
        inos[count] = g_mounts[i].root ? g_mounts[i].root->ino : 0ULL;
        count++;
    }
    mutex_unlock(&g_vfs_lock);

    kprintf("[VFS] Active mounts (%u):\n", count);
    for (UINT32 i = 0U; i < count; i++) {
        kprintf("  %s (root_ino=%llu)\n", paths[i], (unsigned long long)inos[i]);
    }
}


// ==============================================================================
// 4. FILE & DIRECTORY OPERATIONS
// ==============================================================================

static int vfs_open_node(const char* norm, UINT32 flags, VfsNode** out) {
    int rc;
    VfsNode* node = 0;
    mutex_lock(&g_vfs_lock);

    rc = vfs_resolve_node_locked(norm, &node);
    if (rc == VFS_OK) {
        if ((flags & (VFS_O_CREAT | VFS_O_EXCL)) == (VFS_O_CREAT | VFS_O_EXCL)) {
            vfs_node_unref(node);
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_EXIST;
        }
        if (node->type == VFS_NODE_DIR &&
            ((flags & VFS_O_WRONLY) != 0U || (flags & VFS_O_TRUNC) != 0U)) {
            vfs_node_unref(node);
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_ISDIR;
        }
        if (node->ops && node->ops->positioned && (flags & VFS_O_APPEND)) {
            vfs_node_unref(node);
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_INVAL;
        }
        if ((node->type == VFS_NODE_FILE || (node->ops && node->ops->positioned)) &&
            (flags & VFS_O_WRONLY) &&
            (!node->ops || !node->ops->write)) {
            vfs_node_unref(node);
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_ACCESS;
        }
        if ((flags & VFS_O_TRUNC) != 0U && node->type == VFS_NODE_FILE) {
            if (!node->ops || !node->ops->truncate) {
                vfs_node_unref(node);
                mutex_unlock(&g_vfs_lock);
                return VFS_ERR_NOSYS;
            }
            rc = node->ops->truncate(node, 0ULL);
            if (rc != VFS_OK) {
                vfs_node_unref(node);
                mutex_unlock(&g_vfs_lock);
                return rc;
            }
        }
    } else if (rc == VFS_ERR_NOENT && (flags & VFS_O_CREAT) != 0U) {
        char parent[VFS_PATH_MAX];
        char leaf[VFS_NAME_MAX + 1U];
        rc = path_split_parent(norm, parent, sizeof(parent), leaf, sizeof(leaf));
        if (rc != VFS_OK) {
            mutex_unlock(&g_vfs_lock);
            return rc;
        }

        VfsNode* dir = 0;
        rc = vfs_resolve_node_locked(parent, &dir);
        if (rc != VFS_OK) {
            mutex_unlock(&g_vfs_lock);
            return rc;
        }
        if (dir->type != VFS_NODE_DIR) {
            vfs_node_unref(dir);
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_NOTDIR;
        }
        if (!dir->ops || dir->ops->read_only || !dir->ops->create) {
            rc = dir->ops && dir->ops->read_only ? VFS_ERR_ACCESS : VFS_ERR_NOSYS;
            vfs_node_unref(dir);
            mutex_unlock(&g_vfs_lock);
            return rc;
        }

        rc = dir->ops->create(dir, leaf, VFS_NODE_FILE, &node);
        vfs_node_unref(dir);
        if (rc != VFS_OK) {
            mutex_unlock(&g_vfs_lock);
            return rc;
        }
    } else {
        mutex_unlock(&g_vfs_lock);
        return rc;
    }

    mutex_unlock(&g_vfs_lock);

    *out = node;
    return VFS_OK;
}

int vfs_open(const char* path, UINT32 flags, VfsFile** out_file) {
    if (!g_vfs_ready || !out_file) return VFS_ERR_INVAL;
    if ((flags & VFS_O_RDWR) == 0U) return VFS_ERR_INVAL;

    *out_file = 0;
    if ((flags & VFS_O_TRUNC) && !(flags & VFS_O_WRONLY)) return VFS_ERR_ACCESS;

    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0, path, norm, sizeof(norm));
    if (rc != VFS_OK) return rc;

    VfsFile* f = (VfsFile*)kmalloc(sizeof(VfsFile));
    if (!f) return VFS_ERR_NOMEM;

    VfsNode* node = 0;
    rc = vfs_open_node(norm, flags, &node);
    if (rc != VFS_OK) {
        kfree(f);
        return rc;
    }

    f->refs = 1U;
    mutex_init(&f->lock);
    f->node   = node;
    f->offset = 0ULL;
    f->flags  = flags;
    *out_file = f;
    return VFS_OK;
}

void vfs_file_ref(VfsFile* file) {
    UINT64 flags = arch_irq_save();
    file->refs++;
    arch_irq_restore(flags);
}

int vfs_close(VfsFile* file) {
    if (!file) return VFS_ERR_INVAL;
    UINT64 flags = arch_irq_save();
    UINT32 remaining = --file->refs;
    arch_irq_restore(flags);
    if (remaining) return VFS_OK;
    VfsNode* node = file->node;
    file->node = 0;
    kfree(file);
    if (node) {
        vfs_node_unref(node);
    }
    return VFS_OK;
}

long vfs_read(VfsFile* file, void* buf, UINT64 len) {
    if (!file || !file->node) return VFS_ERR_INVAL;
    if ((file->flags & VFS_O_RDONLY) == 0U) return VFS_ERR_ACCESS;
    if (file->node->type == VFS_NODE_DIR) return VFS_ERR_ISDIR;
    if (len == 0ULL) return 0L;
    if (!buf) return VFS_ERR_INVAL;
    if (!file->node->ops || !file->node->ops->read) return VFS_ERR_NOSYS;

    // Never hold file->lock across device reads (e.g. blocking /dev/console).
    if ((file->node->type == VFS_NODE_DEV && !file->node->ops->positioned) ||
        file->node->type == VFS_NODE_PIPE) {
        return file->node->ops->read(file->node, 0ULL, buf, len);
    }

    mutex_lock(&file->lock);
    long n = file->node->ops->read(file->node, file->offset, buf, len);
    if (n > 0L) {
        file->offset += (UINT64)n;
    }
    mutex_unlock(&file->lock);
    return n;
}

long vfs_write(VfsFile* file, const void* buf, UINT64 len) {
    if (!file || !file->node) return VFS_ERR_INVAL;
    if ((file->flags & VFS_O_WRONLY) == 0U) return VFS_ERR_ACCESS;
    if (file->node->type == VFS_NODE_DIR) return VFS_ERR_ISDIR;
    if (len == 0ULL) return 0L;
    if (!buf) return VFS_ERR_INVAL;
    if (!file->node->ops || !file->node->ops->write) return VFS_ERR_NOSYS;

    if ((file->node->type == VFS_NODE_DEV && !file->node->ops->positioned) ||
        file->node->type == VFS_NODE_PIPE) {
        return file->node->ops->write(file->node, 0ULL, buf, len);
    }

    mutex_lock(&file->lock);
    long n;
    if (file->flags & VFS_O_APPEND) {
        // EOF selection and writing must share the filesystem's inode lock.
        n = file->node->ops->append
            ? file->node->ops->append(file->node, buf, len, &file->offset)
            : VFS_ERR_NOSYS;
    } else {
        n = file->node->ops->write(file->node, file->offset, buf, len);
        if (n > 0L) file->offset += (UINT64)n;
    }
    mutex_unlock(&file->lock);
    return n;
}

int vfs_seek(VfsFile* file, long offset, int whence, UINT64* out_pos) {
    if (!file || !file->node) return VFS_ERR_INVAL;
    if (file->node->type == VFS_NODE_PIPE) return VFS_ERR_SPIPE;
    // A directory position is the index of the next entry, including EOF.
    if (file->node->type == VFS_NODE_DIR) {
        if (!file->node->ops || !file->node->ops->readdir) return VFS_ERR_NOSYS;
        if (whence == VFS_SEEK_CUR && offset == 0) {
            mutex_lock(&file->lock);
            if (out_pos) *out_pos = file->offset;
            mutex_unlock(&file->lock);
            return VFS_OK;
        }
        if (whence != VFS_SEEK_SET || offset < 0) return VFS_ERR_INVAL;
        mutex_lock(&file->lock);
        int rc = VFS_OK;
        if (offset > 0) {
            VfsDirent previous;
            int found = file->node->ops->readdir(file->node, (UINT64)offset - 1, &previous);
            if (found <= 0) rc = found < 0 ? found : VFS_ERR_INVAL;
        }
        if (rc == VFS_OK) {
            file->offset = (UINT64)offset;
            if (out_pos) *out_pos = file->offset;
        }
        mutex_unlock(&file->lock);
        return rc;
    }
    int block = file->node->ops && file->node->ops->positioned;
    if (file->node->type != VFS_NODE_FILE && !block) return VFS_ERR_INVAL;
    if (offset == (-VFS_INT64_MAX - 1LL)) return VFS_ERR_INVAL;

    mutex_lock(&file->lock);

    long base = 0L;
    if (whence == VFS_SEEK_SET) {
        base = 0L;
    } else if (whence == VFS_SEEK_CUR) {
        if (file->offset > (UINT64)VFS_INT64_MAX) {
            mutex_unlock(&file->lock);
            return VFS_ERR_INVAL;
        }
        base = (long)file->offset;
    } else if (whence == VFS_SEEK_END) {
        VfsStat st;
        int rc = node_fill_stat(file->node, &st);
        if (rc != VFS_OK || st.size > (UINT64)VFS_INT64_MAX) {
            mutex_unlock(&file->lock);
            return (rc != VFS_OK) ? rc : VFS_ERR_INVAL;
        }
        base = (long)st.size;
    } else {
        mutex_unlock(&file->lock);
        return VFS_ERR_INVAL;
    }

    if ((offset > 0L && base > (VFS_INT64_MAX - offset)) ||
        (offset < 0L && base < (-offset))) {
        mutex_unlock(&file->lock);
        return VFS_ERR_INVAL;
    }

    long target  = base + offset;
    if (block && (UINT64)target > file->node->size) {
        mutex_unlock(&file->lock);
        return VFS_ERR_INVAL;
    }
    file->offset = (UINT64)target;
    mutex_unlock(&file->lock);

    if (out_pos) {
        *out_pos = (UINT64)target;
    }
    return VFS_OK;
}

int vfs_truncate(VfsFile* file, UINT64 new_size) {
    if (!file || !file->node) return VFS_ERR_INVAL;
    if ((file->flags & VFS_O_WRONLY) == 0U) return VFS_ERR_ACCESS;
    if (file->node->type != VFS_NODE_FILE) return VFS_ERR_ISDIR;
    if (!file->node->ops || !file->node->ops->truncate) return VFS_ERR_NOSYS;

    mutex_lock(&file->lock);
    int rc = file->node->ops->truncate(file->node, new_size);
    // ftruncate changes file size without moving the open file offset.
    mutex_unlock(&file->lock);
    return rc;
}

int vfs_stat(const char* path, VfsStat* out) {
    if (!g_vfs_ready || !out) return VFS_ERR_INVAL;

    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0, path, norm, sizeof(norm));
    if (rc != VFS_OK) return rc;

    mutex_lock(&g_vfs_lock);
    VfsNode* node = 0;
    rc = vfs_resolve_node_locked(norm, &node);
    if (rc == VFS_OK) {
        rc = node_fill_stat(node, out);
        vfs_node_unref(node);
    }
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_fstat(VfsFile* file, VfsStat* out) {
    if (!file || !file->node || !out) return VFS_ERR_INVAL;
    return node_fill_stat(file->node, out);
}

// Raw VFS entry points use absolute paths. Only the syscall layer resolves
// user-supplied names relative to the calling task.
int vfs_task_path(const char* path, char out[VFS_PATH_MAX]) {
    Task* t = task_current();
    if (!t || !path || !*path) return VFS_ERR_INVAL;

    // Normalization alone would let "missing/.." or "file/." succeed.
    // Validate each prefix followed by a slash, including a trailing slash.
    char prefix[VFS_PATH_MAX];
    for (UINT32 i = 0; path[i]; i++) {
        if (i + 1U >= VFS_PATH_MAX) return VFS_ERR_NAMETOOLONG;
        if (path[i] == '/' && i && path[i - 1] != '/') {
            prefix[i] = '\0';
            int rc = vfs_normalize_path_from(t->cwd, prefix, out, VFS_PATH_MAX);
            if (rc != VFS_OK) return rc;
            VfsStat st;
            rc = vfs_stat(out, &st);
            if (rc != VFS_OK) return rc;
            if (st.type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;
        }
        prefix[i] = path[i];
    }
    return vfs_normalize_path_from(t->cwd, path, out, VFS_PATH_MAX);
}

int vfs_chdir(const char* path) {
    char norm[VFS_PATH_MAX];
    int rc = vfs_task_path(path, norm);
    if (rc != VFS_OK) return rc;

    // Keep the lookup and publication atomic with respect to directory removal.
    mutex_lock(&g_vfs_lock);
    VfsNode* node = 0;
    rc = vfs_resolve_node_locked(norm, &node);
    if (rc == VFS_OK) {
        if (node->type != VFS_NODE_DIR) rc = VFS_ERR_NOTDIR;
        else vfs_str_copy(task_current()->cwd, SYS_PATH_MAX, norm);
        vfs_node_unref(node);
    }
    mutex_unlock(&g_vfs_lock);
    return rc;
}

// Both paths have already been resolved by the syscall layer. Only regular
// files may move, so directory paths cached by live tasks remain stable.
int vfs_rename_file(const char* from, const char* to) {
    char src[VFS_PATH_MAX], dst[VFS_PATH_MAX];
    char old_name[VFS_NAME_MAX + 1U], new_name[VFS_NAME_MAX + 1U];
    int rc = path_split_parent(from, src, sizeof(src), old_name, sizeof(old_name));
    if (rc != VFS_OK) return rc;
    rc = path_split_parent(to, dst, sizeof(dst), new_name, sizeof(new_name));
    if (rc != VFS_OK) return rc;

    mutex_lock(&g_vfs_lock);
    VfsNode *a = 0, *b = 0;
    const char* tail;
    const VfsMount* source_mount = find_mount_locked(src, &tail);
    if (!source_mount || source_mount != find_mount_locked(dst, &tail)) {
        rc = VFS_ERR_ACCESS;
    } else {
        rc = vfs_resolve_node_locked(src, &a);
        if (rc == VFS_OK) rc = vfs_resolve_node_locked(dst, &b);
        if (rc == VFS_OK) {
            if (a->type != VFS_NODE_DIR || b->type != VFS_NODE_DIR) rc = VFS_ERR_NOTDIR;
            else if (a->ops && a->ops->read_only) rc = VFS_ERR_ACCESS;
            else if (!a->ops || !a->ops->rename_file) rc = VFS_ERR_NOSYS;
            else rc = a->ops->rename_file(a, old_name, b, new_name);
        }
    }
    if (a) vfs_node_unref(a);
    if (b) vfs_node_unref(b);
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_mkdir(const char* path) {
    if (!g_vfs_ready) return VFS_ERR_INVAL;

    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0, path, norm, sizeof(norm));
    if (rc != VFS_OK) return rc;
    if (norm[0] == '/' && norm[1] == '\0') return VFS_ERR_EXIST;

    char parent[VFS_PATH_MAX];
    char leaf[VFS_NAME_MAX + 1U];
    rc = path_split_parent(norm, parent, sizeof(parent), leaf, sizeof(leaf));
    if (rc != VFS_OK) return rc;

    mutex_lock(&g_vfs_lock);
    VfsNode* dir = 0;
    rc = vfs_resolve_node_locked(parent, &dir);
    if (rc != VFS_OK) {
        mutex_unlock(&g_vfs_lock);
        return rc;
    }
    if (dir->type != VFS_NODE_DIR) {
        vfs_node_unref(dir);
        mutex_unlock(&g_vfs_lock);
        return VFS_ERR_NOTDIR;
    }
    if (!dir->ops || dir->ops->read_only || !dir->ops->create) {
        rc = dir->ops && dir->ops->read_only ? VFS_ERR_ACCESS : VFS_ERR_NOSYS;
        vfs_node_unref(dir);
        mutex_unlock(&g_vfs_lock);
        return rc;
    }

    rc = dir->ops->create(dir, leaf, VFS_NODE_DIR, 0);
    vfs_node_unref(dir);
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_unlink(const char* path) {
    if (!g_vfs_ready) return VFS_ERR_INVAL;

    char norm[VFS_PATH_MAX];
    int rc = vfs_normalize_path_from(0, path, norm, sizeof(norm));
    if (rc != VFS_OK) return rc;
    if (norm[0] == '/' && norm[1] == '\0') return VFS_ERR_BUSY;

    mutex_lock(&g_vfs_lock);

    const char* rel;
    const VfsMount* m = find_mount_locked(norm,&rel);
    int busy = m && m->driver && m->driver->fold_case
        ? task_cwd_under(norm,g_fold_root ? 1 : m->path_len) : task_cwd_in_use(norm);
    if (busy) {
        mutex_unlock(&g_vfs_lock);
        return VFS_ERR_BUSY;
    }

    // Refuse removing an active mount point directly.
    for (UINT32 i = 0U; i < VFS_MAX_MOUNTS; i++) {
        if (g_mounts[i].used && same_mount(&g_mounts[i],norm)) {
            mutex_unlock(&g_vfs_lock);
            return VFS_ERR_BUSY;
        }
    }

    char parent[VFS_PATH_MAX];
    char leaf[VFS_NAME_MAX + 1U];
    rc = path_split_parent(norm, parent, sizeof(parent), leaf, sizeof(leaf));
    if (rc != VFS_OK) {
        mutex_unlock(&g_vfs_lock);
        return rc;
    }

    VfsNode* dir = 0;
    rc = vfs_resolve_node_locked(parent, &dir);
    if (rc != VFS_OK) {
        mutex_unlock(&g_vfs_lock);
        return rc;
    }
    if (dir->type != VFS_NODE_DIR) {
        vfs_node_unref(dir);
        mutex_unlock(&g_vfs_lock);
        return VFS_ERR_NOTDIR;
    }
    if (!dir->ops || dir->ops->read_only || !dir->ops->unlink) {
        rc = dir->ops && dir->ops->read_only ? VFS_ERR_ACCESS : VFS_ERR_NOSYS;
        vfs_node_unref(dir);
        mutex_unlock(&g_vfs_lock);
        return rc;
    }

    rc = dir->ops->unlink(dir, leaf);
    vfs_node_unref(dir);
    mutex_unlock(&g_vfs_lock);
    return rc;
}

int vfs_readdir(VfsFile* dir_file, VfsDirent* out) {
    if (!dir_file || !dir_file->node || !out) return VFS_ERR_INVAL;
    if (dir_file->node->type != VFS_NODE_DIR) return VFS_ERR_NOTDIR;
    if (!dir_file->node->ops || !dir_file->node->ops->readdir) return VFS_ERR_NOSYS;

    mutex_lock(&dir_file->lock);
    int rc = dir_file->node->ops->readdir(dir_file->node, dir_file->offset, out);
    if (rc > 0) {
        dir_file->offset++;
    }
    mutex_unlock(&dir_file->lock);
    return rc;
}
