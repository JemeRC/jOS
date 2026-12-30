#ifndef JOS_BLOCK_NODES_H
#define JOS_BLOCK_NODES_H
#include <fs/vfs.h>

void block_nodes_init(void);
// 1 for a unique opt-in disk, 0 when absent, VFS_ERR_BUSY if ambiguous.
int block_home(const char** name);
int block_root(const char** name);
// Borrowed, boot-lifetime partition handle for filesystem drivers only.
VfsNode* block_volume(const char* name);
VfsNode* block_lookup(const char* name);
int block_readdir(UINT64 index, VfsDirent* out);
UINT32 block_node_count(void);
#endif
