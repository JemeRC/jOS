#include <fs/snapshot.h>
#include <lib/string.h>
#include <mm/kheap.h>

// Regular file semantics give each open an independent, finite view. A dup
// shares that view and its offset, even if the kernel log wraps mid-read.
static long snapshot_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    if (offset >= node->size) return 0;
    if (len > node->size - offset) len = node->size - offset;
    memcpy(buf, (const char*)node->fs_data + offset, len);
    return (long)len;
}

static void snapshot_release(VfsNode* node) {
    kfree(node);
}

static const VfsOps snapshot_ops = {
    .read = snapshot_read, .release = snapshot_release
};

int snapshot_create(UINT64 ino, size_t capacity, SnapshotFill fill, VfsNode** out) {
    VfsNode* node = kmalloc(sizeof(*node) + capacity);
    if (!node) return VFS_ERR_NOMEM;
    char* data = (char*)(node + 1);
    vfs_node_init(node, ino, VFS_NODE_FILE, 0444U, &snapshot_ops, data);
    node->size = fill(data, capacity);
    if (node->size > capacity) {
        kfree(node);
        return VFS_ERR_IO;
    }
    *out = node;
    return VFS_OK;
}
