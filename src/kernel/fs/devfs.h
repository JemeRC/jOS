// File: ./src/kernel/fs/devfs.h
// ==============================================================================
// jOS Device Filesystem (devfs) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Exposes standard virtual character devices (/dev/null,
//              /dev/zero, /dev/console) for mounting at /dev.
// ==============================================================================

#ifndef FS_DEVFS_H
#define FS_DEVFS_H

#include <fs/vfs.h>

// Initializes and returns the static /dev root directory node.
VfsNode* devfs_create_root(void);
int devfs_is_console(const VfsNode* node);

#endif
