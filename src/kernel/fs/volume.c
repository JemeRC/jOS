#include <fs/volume.h>

_Static_assert(sizeof(SysFsInfo) == 296, "Preserve the Alpha VI filesystem ABI");

// Detection selects a parser. Only that parser can approve the volume.
// Never reinterpret a failed mount using another driver.
int volume_detect(VfsNode* part, const VolumeDriver** out) {
    if (!part || !part->ops || !part->ops->read || !out) return VFS_ERR_INVAL;
    UINT8 boot[512];
    if (part->size < sizeof(boot)) return VFS_ERR_INVAL;
    if (part->ops->read(part,0,boot,sizeof(boot)) != sizeof(boot)) return VFS_ERR_IO;
    int fat = boot[510] == 0x55 && boot[511] == 0xaa &&
              boot[11] == 0 && boot[12] == 2 && boot[16] && !boot[17] && !boot[18];
    UINT8 magic[2] = {0};
    if (part->size >= 2048 &&
        part->ops->read(part,1024+56,magic,2) != 2) return VFS_ERR_IO;
    int ext = magic[0] == 0x53 && magic[1] == 0xef;
    if (fat == ext) return VFS_ERR_INVAL;
    *out = ext ? &ext2_driver : &fat32_driver;
    return 0;
}
