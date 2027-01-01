// Read-only FAT32 boot volume. LBAs are relative to the supplied device.
#ifndef JOS_BOOT_FAT_H
#define JOS_BOOT_FAT_H

#include "elf_load.h"

typedef int (*BootSectors)(void *ctx, UINT32 lba, UINT32 count, void *dst);
typedef struct {
    UINT32 first, count;
} BootRun;

#define BOOT_RUN_CACHE 32
#define BOOT_FAT_SECTORS 8
typedef struct {
    BootSectors read;
    void *ctx;
    UINT32 fat, data, spc, last, bytes;
    UINT32 fat_length, fat_lba, fat_count, buf_lba;
    UINT8 table[512 * BOOT_FAT_SECTORS] __attribute__((aligned(8)));
    UINT8 buf[512] __attribute__((aligned(8)));
    BootRun runs[BOOT_RUN_CACHE];
    UINT32 used, cursor, index;
} BootFat;

static UINT16 fat16(const UINT8 *p) {
    return p[0] | ((UINT16)p[1] << 8);
}

static UINT32 fat32(const UINT8 *p) {
    return fat16(p) | ((UINT32)fat16(p + 2) << 16);
}

static int fat_valid(BootFat *v, UINT32 cluster) {
    return cluster >= 2 && cluster <= v->last;
}

static UINT32 fat_next(BootFat *v, UINT32 cluster) {
    UINT32 lba = v->fat + cluster / 128;
    if (lba < v->fat_lba || lba - v->fat_lba >= v->fat_count) {
        // Batch sequential chain lookups without crossing into the next FAT.
        UINT32 count = v->fat_length - cluster / 128;
        if (count > BOOT_FAT_SECTORS) count = BOOT_FAT_SECTORS;
        v->fat_count = 0;
        if (!v->read(v->ctx, lba, count, v->table)) return 0;
        v->fat_lba = lba;
        v->fat_count = count;
    }
    return fat32(v->table + (lba - v->fat_lba) * 512 + 4 * (cluster % 128)) & 0x0FFFFFFF;
}

// Validate the exact chain length, including EOC, to reject loops and short
// chains. Coalesce consecutive clusters so normal boots use large reads.
static int fat_index(BootFat *v, UINT32 first) {
    if (!v->bytes) return 0;
    UINT32 clusters = (v->bytes - 1) / (512 * v->spc) + 1;
    if (clusters > v->last - 1) return 0;
    v->used = v->index = 0;
    v->cursor = first;
    UINT32 c = first;
    int full = 0;
    for (UINT32 i = 0; i < clusters; ++i) {
        if (!fat_valid(v, c)) return 0;
        if (!full) {
            BootRun *r = v->used ? &v->runs[v->used - 1] : 0;
            if (r && r->first + r->count == c) ++r->count;
            else if (v->used < BOOT_RUN_CACHE) v->runs[v->used++] = (BootRun){c, 1};
            else full = 1;
        }
        c = fat_next(v, c);
    }
    return c >= 0x0FFFFFF8;
}

// Beyond the extent cache keep a forward cursor, rewinding on backwards seeks.
static int fat_locate(BootFat *v, UINT32 index, BootRun *out) {
    UINT32 skip = index;
    for (UINT32 i = 0; i < v->used; ++i) {
        BootRun *r = &v->runs[i];
        if (skip < r->count) {
            out->first = r->first + skip;
            out->count = r->count - skip;
            return 1;
        }
        skip -= r->count;
    }
    if (index < v->index || v->index < index - skip) {
        BootRun *r = &v->runs[v->used - 1];
        v->index = index - skip - 1;
        v->cursor = r->first + r->count - 1;
    }
    while (v->index < index) {
        UINT32 next = fat_next(v, v->cursor);
        if (!fat_valid(v, next)) return 0;
        v->cursor = next;
        ++v->index;
    }
    out->first = v->cursor;
    out->count = 1;
    return 1;
}

static int fat_read(void *ctx, UINT64 offset, void *dst, UINT32 n) {
    BootFat *v = ctx;
    if (offset > v->bytes || n > v->bytes - offset) return 0;
    UINT8 *d = dst;
    UINT32 pos = (UINT32)offset;
    while (n) {
        BootRun run;
        UINT32 sector = pos / 512, in_cluster = sector % v->spc;
        if (!fat_locate(v, sector / v->spc, &run)) return 0;
        UINT32 lba = v->data + (run.first - 2) * v->spc + in_cluster;
        UINT32 chunk, within = pos % 512;
        if (within || n < 512) {
            if (v->buf_lba != lba) {
                v->buf_lba = ~0U;
                if (!v->read(v->ctx, lba, 1, v->buf)) return 0;
                v->buf_lba = lba;
            }
            chunk = 512 - within;
            if (chunk > n) chunk = n;
            boot_copy(d, v->buf + within, chunk);
        } else {
            UINT32 count = run.count * v->spc - in_cluster;
            if (count > n / 512) count = n / 512;
            if (!v->read(v->ctx, lba, count, d)) return 0;
            chunk = count * 512;
        }
        pos += chunk;
        d += chunk;
        n -= chunk;
    }
    return 1;
}

static int fat_find(BootFat *v, UINT32 root) {
    static const char name[] = "KRNL64  ELF";
    UINT32 anchor = root, distance = 0, power = 1;
    while (fat_valid(v, root)) {
        UINT32 lba = v->data + (root - 2) * v->spc;
        for (UINT32 i = 0; i < v->spc; ++i) {
            if (!v->read(v->ctx, lba + i, 1, v->buf)) return 0;
            for (UINT32 j = 0; j < 512; j += 32) {
                const UINT8 *e = v->buf + j;
                if (!e[0]) return 0;
                if (e[0] == 0xE5 || (e[11] & 0x18)) continue;
                UINT32 k = 0;
                while (k < 11 && e[k] == name[k]) ++k;
                if (k == 11) {
                    v->bytes = fat32(e + 28);
                    return fat_index(v, ((UINT32)(fat16(e + 20) & 0xFFF) << 16) | fat16(e + 26));
                }
            }
        }
        // Brent's cycle detection avoids a fixed directory length limit.
        root = fat_next(v, root);
        if (root == anchor) return 0;
        if (++distance == power) {
            anchor = root;
            distance = 0;
            power *= 2;
        }
    }
    return 0;
}

static int fat_open(BootFat *v, BootSectors read, void *ctx, UINT32 sectors, BootReader *file) {
    v->ctx = ctx;
    v->read = read;
    v->fat_lba = v->buf_lba = ~0U;
    UINT8 *b = v->buf;
    if (!sectors || !read(ctx, 0, 1, b) || fat16(b + 510) != 0xAA55) return 0;
    UINT32 start = 0;
    if (fat16(b + 11) != 512 || fat16(b + 17) || fat16(b + 22)) {
        // virt boards also accept an image with a FAT32 first MBR partition.
        start = fat32(b + 454);
        UINT32 size = fat32(b + 458);
        if (!start || start >= sectors || size > sectors - start ||
            !read(ctx, start, 1, b) || fat16(b + 510) != 0xAA55) return 0;
        sectors = size;
    }
    UINT32 total = fat32(b + 32), reserved = fat16(b + 14);
    UINT32 copies = b[16], length = fat32(b + 36);
    UINT32 active = (b[40] & 0x80) ? (b[40] & 15) : 0;
    v->spc = b[13];
    if (fat16(b + 11) != 512 || fat16(b + 17) || fat16(b + 22) ||
        !v->spc || v->spc > 128 || (v->spc & (v->spc - 1)) ||
        total > sectors || !reserved || reserved >= total || !length ||
        active >= copies || length > (total - reserved) / copies) return 0;
    UINT32 data = reserved + copies * length;
    v->last = 1 + (total - data) / v->spc;
    if (v->last >= 0x0FFFFFF0 || v->last / 128 >= length) return 0;
    v->fat_length = length;
    v->fat_count = 0;
    v->fat = start + reserved + active * length;
    v->data = start + data;
    if (!fat_find(v, fat32(b + 44))) return 0;
    file->ctx = v;
    file->read = fat_read;
    file->size = v->bytes;
    return 1;
}
#endif
