// Read-only per-open views. The virtual directory is never a disk driver.
#include <fs/procfs.h>
#include <fs/snapshot.h>
#include <arch/capabilities.h>
#include <arch/user_abi.h>
#include <arch/time.h>
#include <compat/registry.h>
#include <lib/kprintf.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <sched/task.h>

#define PROC_ROOT 200000ULL

static size_t memory_info(char* data, size_t capacity) {
    return kformat(data, capacity, "MemTotal: %llu KiB\nMemFree: %llu KiB\n",
                   (unsigned long long)(pmm_get_total_pages() * (PAGE_SIZE / 1024)),
                   (unsigned long long)(pmm_get_free_pages() * (PAGE_SIZE / 1024)));
}

static size_t uptime(char* data, size_t capacity) {
    return kformat(data, capacity, "%llu ms\n", (unsigned long long)time_get_ms());
}

static size_t compatibility(char* data, size_t capacity) {
    size_t used = kformat(data, capacity, "System Format Support\n");
    for (unsigned i = 0;; ++i) {
        const CompatProfile* p = compat_profile((ProcessABI)i);
        if (!p) break;
        const char* scope = compat_available(p, ARCH_IMAGE_CPU) ? p->scope : "detect only";
        used += kformat(data + used, capacity - used, "%s %s %s\n", p->name, p->formats, scope);
    }
    return used;
}

static const struct {
    const char* name;
    size_t capacity;
    SnapshotFill fill;
} entries[] = {
    { "cpuinfo", 512, cpu_snapshot },
    { "meminfo", 128, memory_info },
    { "uptime", 64, uptime },
    { "tasks", 64 + SCHED_MAX_TASKS * (TASK_NAME_MAX + 64), sched_snapshot },
    { "compat", 512, compatibility },
    { "mounts", 32 + VFS_MAX_MOUNTS * (VFS_PATH_MAX + 32), vfs_mount_snapshot_locked }
};
#define ENTRY_COUNT (sizeof(entries) / sizeof(*entries))

static int lookup(VfsNode* dir, const char* name, VfsNode** out) {
    (void)dir;
    for (unsigned i = 0; i < ENTRY_COUNT; ++i)
        if (!strcmp(name, entries[i].name))
            return snapshot_create(PROC_ROOT + 1 + i, entries[i].capacity, entries[i].fill, out);
    return VFS_ERR_NOENT;
}

static int list(VfsNode* dir, UINT64 i, VfsDirent* out) {
    (void)dir;
    if (i >= ENTRY_COUNT) return 0;
    out->ino = PROC_ROOT + 1 + i;
    out->type = VFS_NODE_FILE;
    out->size = 0;
    memcpy(out->name, entries[i].name, strlen(entries[i].name) + 1);
    return 1;
}

static const VfsOps proc_ops = {
    .lookup = lookup, .readdir = list, .read_only = 1
};

int procfs_mount(void) {
    // Older roots may have no mount point. Do not write to such a disk
    // or hide a user's existing file or nonempty directory.
    VfsFile* dir;
    int rc = vfs_open("/proc", VFS_O_RDONLY, &dir);
    if (!rc) {
        VfsDirent first;
        rc = vfs_readdir(dir, &first);
        vfs_close(dir);
        if (rc) return rc > 0 ? VFS_ERR_NOTEMPTY : rc;
    } else if (rc != VFS_ERR_NOENT) return rc;

    static VfsNode root;
    vfs_node_init(&root, PROC_ROOT, VFS_NODE_DIR, 0555U, &proc_ops, 0);
    return vfs_mount("/proc", &root);
}
