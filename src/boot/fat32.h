// FAT32 reader for the memory-backed disk shared by ARM64 and RV64.
#ifndef BOOT_FAT32_H
#define BOOT_FAT32_H

#define DISK_IMAGE_SIZE (64ULL * 1024ULL * 1024ULL)

typedef struct {
    const UINT8* fat;
    const UINT8* data;
    UINT32 cluster_bytes;
    UINT32 clusters;
} Fat32Disk;

static const UINT8* FatCluster(const Fat32Disk* fs, UINT32 index) {
    if (index < 2 || index - 2 >= fs->clusters) return 0;
    return fs->data + (index - 2) * fs->cluster_bytes;
}

static UINT32 FatNext(const Fat32Disk* fs, UINT32 index) {
    return read_u32(fs->fat + index * 4U) & 0x0FFFFFFFU;
}

// Return the exact length, or zero for an absent, malformed or truncated file.
static UINT32 LoadKernelFile(const UINT8* disk, UINT8* dest, UINT64 capacity) {
    const UINT8* bpb = disk;
    UINT32 start = 0;
    if (read_u16(bpb + 11) != 512) {
        start = read_u32(disk + 0x1C6); // First MBR partition
        if (start >= DISK_IMAGE_SIZE / 512) return 0;
        bpb += start * 512;
    }
    UINT32 spc = bpb[13];
    UINT32 reserved = read_u16(bpb + 14);
    UINT32 total = read_u32(bpb + 32);
    UINT32 fat_sectors = read_u32(bpb + 36);
    UINT64 data = reserved + (UINT64)bpb[16] * fat_sectors;
    if (read_u16(bpb + 11) != 512 || !spc || spc > 128 || (spc & (spc - 1)) ||
        !reserved || !bpb[16] || !fat_sectors || data >= total ||
        total > DISK_IMAGE_SIZE / 512 - start) return 0;

    Fat32Disk fs = {
        .fat = bpb + reserved * 512,
        .data = bpb + data * 512,
        .cluster_bytes = spc * 512,
        .clusters = (UINT32)(total - data) / spc,
    };
    if (fs.clusters + 2 > fat_sectors * 128U) return 0;

    UINT32 dir = read_u32(bpb + 44) & 0x0FFFFFFFU;
    for (UINT32 hop = 0; hop < fs.clusters; hop++) {
        const UINT8* block = FatCluster(&fs, dir);
        if (!block) return 0;
        for (UINT32 off = 0; off < fs.cluster_bytes; off += 32) {
            const UINT8* entry = block + off;
            if (!entry[0]) return 0;
            if (entry[0] == 0xE5 || (entry[11] & 0x18) ||
                Boot_Memcmp(entry, KERNEL_FILE_NAME, 11)) continue;

            UINT32 cluster = ((UINT32)read_u16(entry + 20) << 16 |
                              read_u16(entry + 26)) & 0x0FFFFFFFU;
            UINT32 size = read_u32(entry + 28);
            if (!size || size > capacity) return 0;
            UINT32 left = size;
            while (left) {
                const UINT8* src = FatCluster(&fs, cluster);
                if (!src) return 0;
                UINT32 n = left < fs.cluster_bytes ? left : fs.cluster_bytes;
                Boot_Memcpy(dest, src, n);
                dest += n;
                left -= n;
                cluster = FatNext(&fs, cluster);
            }
            return cluster >= 0x0FFFFFF8U ? size : 0;
        }
        dir = FatNext(&fs, dir);
    }
    return 0;
}

#endif
