#ifndef JOS_FS_SNAPSHOT_H
#define JOS_FS_SNAPSHOT_H

#include <fs/vfs.h>
#include <stddef.h>

typedef size_t (*SnapshotFill)(char* data, size_t capacity);
// The lookup callback holds the VFS lock. Fill must not re-enter the VFS.
int snapshot_create(UINT64 ino, size_t capacity, SnapshotFill fill, VfsNode** out);

#endif
