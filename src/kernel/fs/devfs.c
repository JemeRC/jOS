// File: ./src/kernel/fs/devfs.c
// ==============================================================================
// jOS Device Filesystem (devfs) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Provides character devices and per-open diagnostic snapshots.
//              Console reads block on drivers/input.h until at least 1 byte
//              arrives, then drain any queued bytes without blocking.
// ==============================================================================

#include <arch/capabilities.h>
#include <fs/devfs.h>
#include <fs/block_nodes.h>
#include <drivers/input.h>
#include <sched/task.h>
#include <lib/console.h>
#include <lib/string.h>
#include <lib/klog.h>
#include <drivers/core/device.h>
#include <mm/kheap.h>

#define DEVFS_INO_ROOT    100000ULL
#define DEVFS_INO_NULL    100001ULL
#define DEVFS_INO_ZERO    100002ULL
#define DEVFS_INO_CONSOLE 100003ULL
#define DEVFS_INO_KMSG    100004ULL
#define DEVFS_INO_DEVICES 100005ULL
#define DEVFS_INO_CPUINFO 100006ULL

static VfsNode g_dev_root;
static VfsNode g_dev_null;
static VfsNode g_dev_zero;
static VfsNode g_dev_console;
static int     g_devfs_ready = 0;

static int devfs_str_eq(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void devfs_str_copy(char* dst, const char* src) {
    UINT64 i = 0ULL;
    while (src[i] != '\0' && i < VFS_NAME_MAX) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static void devfs_release_noop(VfsNode* node) {
    (void)node;
}

static long dev_null_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    (void)node; (void)offset; (void)buf; (void)len;
    return 0L;
}

static long dev_null_write(VfsNode* node, UINT64 offset, const void* buf, UINT64 len) {
    (void)node; (void)offset; (void)buf;
    return (long)len;
}

static long dev_zero_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    (void)node; (void)offset;
    UINT8* p = (UINT8*)buf;
    for (UINT64 i = 0ULL; i < len; i++) {
        p[i] = 0U;
    }
    return (long)len;
}

static long dev_console_read(VfsNode* node, UINT64 offset, void* buf, UINT64 len) {
    (void)node; (void)offset;
    if (len == 0ULL) return 0L;

    UINT8* p = (UINT8*)buf;
    if (task_current()->background) return 0;
    p[0] = (UINT8)input_getc();
    if (task_current()->interrupted) return 0;
    UINT64 got = 1ULL;

    while (got < len) {
        char ch = 0;
        if (!input_try_getc(&ch)) break;
        p[got++] = (UINT8)ch;
    }
    return (long)got;
}

static long dev_console_write(VfsNode* node, UINT64 offset, const void* buf, UINT64 len) {
    (void)node; (void)offset;
    const char* p = (const char*)buf;
    for (UINT64 i = 0ULL; i < len; i++) {
        console_putc(p[i]);
    }
    return (long)len;
}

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

static int snapshot_open(UINT64 ino, VfsNode** out) {
    size_t capacity = ino == DEVFS_INO_KMSG ? KLOG_CAPACITY : DEVICE_CAPACITY;
    VfsNode* node = kmalloc(sizeof(*node) + capacity);
    if (!node) return VFS_ERR_NOMEM;
    char* data = (char*)(node + 1);
    vfs_node_init(node, ino, VFS_NODE_FILE, 0444U, &snapshot_ops, data);
    node->size = ino == DEVFS_INO_KMSG ? klog_snapshot(data, capacity, LOG_DEBUG)
               : ino == DEVFS_INO_CPUINFO ? cpu_snapshot(data, capacity)
               : devices_snapshot(data, capacity);
    *out = node;
    return VFS_OK;
}

static int devfs_lookup(VfsNode* dir, const char* name, VfsNode** out) {
    (void)dir;
    VfsNode* target = 0;
    if (devfs_str_eq(name, "null"))         target = &g_dev_null;
    else if (devfs_str_eq(name, "zero"))    target = &g_dev_zero;
    else if (devfs_str_eq(name, "console")) target = &g_dev_console;
    else if (devfs_str_eq(name, "kmsg"))    return snapshot_open(DEVFS_INO_KMSG, out);
    else if (devfs_str_eq(name, "cpuinfo")) return snapshot_open(DEVFS_INO_CPUINFO, out);
    else if (devfs_str_eq(name, "devices")) return snapshot_open(DEVFS_INO_DEVICES, out);
    else target = block_lookup(name);
    if (!target) return VFS_ERR_NOENT;
    vfs_node_ref(target);
    *out = target;
    return VFS_OK;
}

static int devfs_readdir(VfsNode* dir, UINT64 index, VfsDirent* out) {
    (void)dir;
    const char* name = 0;
    UINT64      ino  = 0ULL;

    if (index == 0ULL)      { name = "null";    ino = DEVFS_INO_NULL; }
    else if (index == 1ULL) { name = "zero";    ino = DEVFS_INO_ZERO; }
    else if (index == 2ULL) { name = "console"; ino = DEVFS_INO_CONSOLE; }
    else if (index == 3ULL) { name = "kmsg";    ino = DEVFS_INO_KMSG; }
    else if (index == 4ULL) { name = "devices"; ino = DEVFS_INO_DEVICES; }
    else if (index == 5ULL) { name = "cpuinfo"; ino = DEVFS_INO_CPUINFO; }
    else return block_readdir(index - 6, out);

    out->ino  = ino;
    out->type = (ino == DEVFS_INO_KMSG || ino == DEVFS_INO_DEVICES || ino == DEVFS_INO_CPUINFO) ? VFS_NODE_FILE : VFS_NODE_DEV;
    out->size = 0ULL;
    devfs_str_copy(out->name, name);
    return 1;
}

static const VfsOps g_dev_root_ops = {
    .lookup  = devfs_lookup,
    .readdir = devfs_readdir,
    .release = devfs_release_noop
};

static const VfsOps g_dev_null_ops = {
    .read    = dev_null_read,
    .write   = dev_null_write,
    .release = devfs_release_noop
};

static const VfsOps g_dev_zero_ops = {
    .read    = dev_zero_read,
    .write   = dev_null_write,
    .release = devfs_release_noop
};

static const VfsOps g_dev_console_ops = {
    .read    = dev_console_read,
    .write   = dev_console_write,
    .release = devfs_release_noop
};

int devfs_is_console(const VfsNode* node) {
    return node == &g_dev_console;
}

VfsNode* devfs_create_root(void) {
    if (!g_devfs_ready) {
        vfs_node_init(&g_dev_root,    DEVFS_INO_ROOT,    VFS_NODE_DIR, 0755U, &g_dev_root_ops,    0);
        vfs_node_init(&g_dev_null,    DEVFS_INO_NULL,    VFS_NODE_DEV, 0666U, &g_dev_null_ops,    0);
        vfs_node_init(&g_dev_zero,    DEVFS_INO_ZERO,    VFS_NODE_DEV, 0666U, &g_dev_zero_ops,    0);
        vfs_node_init(&g_dev_console, DEVFS_INO_CONSOLE, VFS_NODE_DEV, 0666U, &g_dev_console_ops, 0);
        block_nodes_init();
        g_devfs_ready = 1;
    }
    return &g_dev_root;
}
