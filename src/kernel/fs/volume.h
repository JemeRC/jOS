#ifndef JOS_VOLUME_H
#define JOS_VOLUME_H
#include <fs/vfs.h>

// Mount operations are distinct from file operations. A driver owns its
// root and frees the volume on final release. Never call back into VFS
// mount management while handling one of these operations.
typedef struct {
    UINT32 kind;
    int fold_case;
    int (*mount)(VfsNode* partition, int read_only, VfsNode** root);
    int (*busy)(VfsNode* root);
    int (*sync)(VfsNode* root);  // Optional on a read-only filesystem
    void (*info)(VfsNode* root, SysFsInfo* out);
} VolumeDriver;

extern const VolumeDriver fat32_driver;
extern const VolumeDriver ext2_driver;

int volume_detect(VfsNode* partition, const VolumeDriver** out);
#endif
