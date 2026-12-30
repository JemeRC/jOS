#ifndef JOS_BLOCK_H
#define JOS_BLOCK_H

#include <bootinfo.h>
#include <stddef.h>

enum { BLOCK_OK, BLOCK_INVALID = -1, BLOCK_RANGE = -2, BLOCK_READ_ONLY = -3, BLOCK_IO = -4 };

// Synchronous, whole logical blocks. Callbacks return zero or a negative status.
// A null write callback denotes a read-only device.
typedef struct BlockDevice {
    UINT64 count;
    UINT32 size;
    void* ctx;
    int (*read)(void* ctx, UINT64 first, UINT32 count, void* dst);
    int (*write)(void* ctx, UINT64 first, UINT32 count, const void* src);
} BlockDevice;

int block_read(const BlockDevice* b, UINT64 first, UINT32 count, void* dst, size_t bytes);
int block_write(const BlockDevice* b, UINT64 first, UINT32 count, const void* src, size_t bytes);
int ramdisk_init(void);
#endif
