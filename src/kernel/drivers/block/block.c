#include <drivers/block/block.h>

static int validate(const BlockDevice* b, UINT64 first, UINT32 count, const void* buf, size_t bytes) {
    if (!b || !b->read || !b->size || !b->count || !buf || !count) return BLOCK_INVALID;
    if (first >= b->count || count > b->count - first || count > bytes / b->size)
        return BLOCK_RANGE;
    return BLOCK_OK;
}

int block_read(const BlockDevice* b, UINT64 first, UINT32 count, void* dst, size_t bytes) {
    int rc = validate(b, first, count, dst, bytes);
    if (rc) return rc;
    return b->read(b->ctx, first, count, dst);
}

int block_write(const BlockDevice* b, UINT64 first, UINT32 count, const void* src, size_t bytes) {
    int rc = validate(b, first, count, src, bytes);
    if (rc) return rc;
    if (!b->write) return BLOCK_READ_ONLY;
    return b->write(b->ctx, first, count, src);
}
