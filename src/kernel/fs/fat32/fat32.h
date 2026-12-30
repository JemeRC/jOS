#ifndef JOS_FAT32_H
#define JOS_FAT32_H

#include <fs/vfs.h>

// The mount table serializes mount, sync and unmount. Each FAT volume
// serializes file operations separately, including the append offset.
int fat32_mount(VfsNode* partition, int read_only, VfsNode** root);
int fat32_busy(VfsNode* root);
int fat32_sync(VfsNode* root);
void fat32_info(VfsNode* root, SysFsInfo* out);

#endif
