// File: ./src/kernel/fs/vfs.h
// ==============================================================================
// jOS Virtual File System (VFS) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the mount table, normalized path resolution, reference-
//              counted VfsNode / VfsOps driver interface, and VfsFile handles
//              used by kernel subsystems and future user-space syscalls.
// ==============================================================================

#ifndef FS_VFS_H
#define FS_VFS_H

#include <bootinfo.h>
#include <stddef.h>
#include <syscall_abi.h>
#include <sync/sync.h>

// ==============================================================================
// 0. LIMITS, ERROR CODES, OPEN FLAGS, AND SEEK ORIGINS
// ==============================================================================

#define VFS_NAME_MAX       63U
#define VFS_PATH_MAX       256U
#define VFS_MAX_MOUNTS     8U

#define VFS_OK              0
#define VFS_ERR_INVAL      -1
#define VFS_ERR_NOENT      -2
#define VFS_ERR_EXIST      -3
#define VFS_ERR_ISDIR      -4
#define VFS_ERR_NOTDIR     -5
#define VFS_ERR_NOTEMPTY   -6
#define VFS_ERR_ACCESS     -7
#define VFS_ERR_NOMEM      -8
#define VFS_ERR_BUSY       -9
#define VFS_ERR_NAMETOOLONG -10
#define VFS_ERR_NOSYS      -11
#define VFS_ERR_FBIG       -12
#define VFS_ERR_MFILE      -14
#define VFS_ERR_PIPE       -16
#define VFS_ERR_SPIPE      -17
#define VFS_ERR_IO         -23
#define VFS_ERR_NOSPC      -24

// Explicit bitmask flags (VFS_O_RDWR == VFS_O_RDONLY | VFS_O_WRONLY).
#define VFS_O_RDONLY       (1U << 0)
#define VFS_O_WRONLY       (1U << 1)
#define VFS_O_RDWR         (VFS_O_RDONLY | VFS_O_WRONLY)
#define VFS_O_CREAT        (1U << 2)
#define VFS_O_TRUNC        (1U << 3)
#define VFS_O_APPEND       (1U << 4)
#define VFS_O_EXCL         (1U << 5)

#define VFS_SEEK_SET       0
#define VFS_SEEK_CUR       1
#define VFS_SEEK_END       2

// ==============================================================================
// 1. CORE VFS TYPES
// ==============================================================================

typedef enum {
    VFS_NODE_FILE = 1,
    VFS_NODE_DIR  = 2,
    VFS_NODE_DEV  = 3,
    VFS_NODE_PIPE = 4
} VfsNodeType;

typedef struct VfsStat {
    UINT64      ino;
    VfsNodeType type;
    UINT64      size;
    UINT32      mode;
} VfsStat;

typedef struct VfsDirent {
    UINT64      ino;
    VfsNodeType type;
    UINT64      size;
    char        name[VFS_NAME_MAX + 1U];
} VfsDirent;

typedef struct VfsNode VfsNode;
typedef struct VfsOps  VfsOps;

struct VfsOps {
    // A block device has a shared open-file offset and a fixed extent.
    int positioned;
    int read_only;  // Directory rejects all mutations with ACCESS.
    long (*read)(VfsNode* node, UINT64 offset, void* buf, UINT64 len);
    long (*append)(VfsNode* node, const void* buf, UINT64 len, UINT64* end);
    long (*write)(VfsNode* node, UINT64 offset, const void* buf, UINT64 len);
    int  (*truncate)(VfsNode* node, UINT64 new_size);
    int  (*stat)(VfsNode* node, VfsStat* out);

    // lookup() and create() (when out != NULL) MUST return *out with +1 refcount.
    int  (*lookup)(VfsNode* dir, const char* name, VfsNode** out);
    int  (*create)(VfsNode* dir, const char* name, VfsNodeType type, VfsNode** out);
    int  (*rename_file)(VfsNode* from, const char* old_name,
                        VfsNode* to, const char* new_name);
    int  (*unlink)(VfsNode* dir, const char* name);

    // readdir() returns 1 if an entry was filled, 0 at end-of-dir, < 0 on error.
    // Virtual '.' and '..' entries are handled during path normalization.
    int  (*readdir)(VfsNode* dir, UINT64 index, VfsDirent* out);

    // Invoked once node->refcount reaches 0 (outside IRQ-masked sections).
    void (*release)(VfsNode* node);
};

struct VfsNode {
    UINT64        ino;
    VfsNodeType   type;
    UINT64        size;
    UINT32        mode;
    UINT32        refcount;
    const VfsOps* ops;
    void*         fs_data;
};

typedef struct VfsFile {
    UINT32   refs;  // Duplicated descriptors share this handle and its offset.
    Mutex    lock;
    VfsNode* node;
    UINT64   offset;
    UINT32   flags;
} VfsFile;

// ==============================================================================
// 2. VFS PUBLIC API
// ==============================================================================

void vfs_init(void);

// Initializes a VfsNode with refcount = 1.
void vfs_node_init(VfsNode* node, UINT64 ino, VfsNodeType type,
                   UINT32 mode, const VfsOps* ops, void* fs_data);
void vfs_node_ref(VfsNode* node);
void vfs_node_unref(VfsNode* node);

// Normalizes 'path' (relative to 'cwd', or "/" when cwd == NULL) into 'out'.
int  vfs_normalize_path_from(const char* cwd, const char* path,
                             char* out, UINT64 out_size);

// Mounts filesystem root node at 'path'. On success, the mount table assumes
// ownership of one reference to 'root' (caller must NOT unref it).
int  vfs_mount(const char* path, VfsNode* root);
// For diagnostic file lookup only. Caller already holds the VFS lock.
size_t vfs_mount_snapshot_locked(char* buf, size_t capacity);
void vfs_dump_mounts(void);
// Boot only. Return 1 if mounted, 0 if absent, negative on failure.
int  vfs_mount_home(void);
int  vfs_mount_root(void);
int  vfs_mount_disk(const char* device, const char* path, int read_only);
int  vfs_umount(const char* path);
int  vfs_sync(void);
int  vfs_fsinfo(UINT64 index, SysFsInfo* out);

int  vfs_pipe(VfsFile** reader, VfsFile** writer);
int  vfs_open(const char* path, UINT32 flags, VfsFile** out_file);
void vfs_file_ref(VfsFile* file);
int  vfs_close(VfsFile* file);

long vfs_read(VfsFile* file, void* buf, UINT64 len);
long vfs_write(VfsFile* file, const void* buf, UINT64 len);
int  vfs_seek(VfsFile* file, long offset, int whence, UINT64* out_pos);
int  vfs_truncate(VfsFile* file, UINT64 new_size);

int  vfs_stat(const char* path, VfsStat* out);
int  vfs_fstat(VfsFile* file, VfsStat* out);
int  vfs_mkdir(const char* path);
int  vfs_chdir(const char* path);
int  vfs_rename_file(const char* from, const char* to);
// Resolve a task-relative path and check directories before collapsing '..'.
int  vfs_task_path(const char* path, char out[VFS_PATH_MAX]);
int  vfs_unlink(const char* path);

// Reads the next directory entry into 'out'.
// Returns 1 on entry read, 0 on end-of-directory, or negative VFS_ERR_*.
int  vfs_readdir(VfsFile* dir_file, VfsDirent* out);

#endif
