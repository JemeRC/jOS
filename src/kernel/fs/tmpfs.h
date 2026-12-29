// File: ./src/kernel/fs/tmpfs.h
// ==============================================================================
// jOS In-Memory Temporary Filesystem (tmpfs) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Creates heap-backed VFS trees supporting regular files and
//              directories with Unix open-while-unlinked refcount semantics.
// ==============================================================================

#ifndef FS_TMPFS_H
#define FS_TMPFS_H

#include <fs/vfs.h>

#define TMPFS_MAX_FILE_SIZE (16ULL * 1024ULL * 1024ULL)

// Allocates a fresh tmpfs root directory node (refcount = 1).
VfsNode* tmpfs_create_root(void);

#endif