#include <drivers/block/partition.h>
#include <lib/string.h>

// All three jOS targets are little-endian. Avoid unaligned loads.
static UINT32 le32(const UINT8* p) {
    UINT32 value;
    memcpy(&value, p, 4);
    return value;
}
static UINT64 le64(const UINT8* p) {
    UINT64 value;
    memcpy(&value, p, 8);
    return value;
}

static UINT32 crc32(UINT32 crc, const UINT8* p, UINT32 len) {
    for (UINT32 i = 0; i < len; i++) {
        crc ^= p[i];
        for (unsigned j = 0; j < 8; j++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0U);
    }
    return crc;
}

static int add(PartitionTable* t, UINT32 number, UINT64 first, UINT64 count, int scratch) {
    if (t->used == PARTITION_LIMIT) return BLOCK_RANGE;
    for (UINT32 i = 0; i < t->used; i++) {
        const Partition* p = &t->entries[i];
        if (first < p->first+p->count && p->first < first+count) return BLOCK_INVALID;
    }
    t->entries[t->used++] = (Partition){ .first = first, .count = count,
                                              .number = number, .scratch = scratch };
    return BLOCK_OK;
}

typedef struct {
    UINT8 guid[16];
    UINT64 first, last;
    UINT32 count, stride, crc;
} Header;

static int sector(const BlockDevice* disk, UINT64 lba, UINT8* buf) {
    return block_read(disk, lba, 1, buf, 512);
}

static int gpt(const BlockDevice* disk, int backup, Header* h, PartitionTable* table) {
    static const UINT8 empty[16];
    // Reserved for the disposable test image in tests/storage_image.py.
    static const UINT8 scratch_type[16] = {
        0x4a,0x4f,0x53,0x54,0x45,0x53,0x54,0x41,0x80,0x53,0x43,0x52,0x41,0x54,0x43,0x48
    };
    // Dedicated type shared by the 37 MiB jOS volumes in tools/root_image.py.
    static const UINT8 fat_type[16] = {
        0x4a,0x4f,0x53,0x46,0x41,0x54,0x33,0x42,0x80,0x56,0x4f,0x4c,0x55,0x4d,0x45,0x31
    };
    // A name alone never grants access. Only the dedicated FAT32 type,
    // layout and both intact GPT copies can opt in to an automatic mount.
    static const UINT8 root_name[72] = {
        'j',0,'O',0,'S',0,' ',0,'R',0,'o',0,'o',0,'t',0
    };
    static const UINT8 home_name[72] = {
        'j',0,'O',0,'S',0,' ',0,'H',0,'o',0,'m',0,'e',0
    };
    UINT64 end = disk->count - 1;
    UINT64 lba = backup ? end : 1;
    UINT8 buf[512];
    if (sector(disk, lba, buf)) return BLOCK_IO;
    UINT32 size = le32(buf+12), expected = le32(buf+16);
    if (memcmp(buf, "EFI PART", 8) || le32(buf+8) != 0x10000 || size < 92 ||
        size > 512 || le32(buf+20) || le64(buf+24) != lba ||
        le64(buf+32) != (backup ? 1 : end)) return BLOCK_INVALID;
    memset(buf+16, 0, 4);
    if (~crc32(~0U, buf, size) != expected) return BLOCK_INVALID;
    UINT64 start = le64(buf+72);
    *h = (Header){ .first = le64(buf+40), .last = le64(buf+48), .count = le32(buf+80),
                   .stride = le32(buf+84), .crc = le32(buf+88) };
    memcpy(h->guid, buf+56, 16);
    if (!memcmp(h->guid, empty, 16) || !h->count || h->count > 128 ||
        (h->stride != 128 && h->stride != 256 && h->stride != 512)) return BLOCK_INVALID;
    UINT32 bytes = h->count * h->stride;
    UINT32 sectors = (bytes+511)/512;
    UINT32 reserved = sectors < 32 ? 32 : sectors;
    if (end < 2ULL*reserved+3 || h->first < 2+reserved || h->last >= end-reserved ||
        h->first > h->last || start < 2 || start > end-sectors ||
        (backup ? start <= h->last : start+sectors > h->first)) return BLOCK_RANGE;
    UINT32 crc = ~0U;
    UINT8 guids[PARTITION_LIMIT][16];
    table->scheme = PART_GPT;
    table->used = 0;
    for (UINT32 i = 0; i < sectors; i++) {
        if (sector(disk, start+i, buf)) return BLOCK_IO;
        UINT32 len = bytes > 512 ? 512 : bytes;
        crc = crc32(crc, buf, len);
        bytes -= len;
        for (UINT32 off = 0; off < len; off += h->stride) {
            const UINT8* entry = buf + off;
            if (!memcmp(entry, empty, 16)) continue;
            if (!memcmp(entry+16, empty, 16)) return BLOCK_INVALID;
            for (UINT32 j = 0; j < table->used; j++)
                if (!memcmp(guids[j], entry+16, 16)) return BLOCK_INVALID;
            UINT64 first = le64(entry+32), last = le64(entry+40);
            if (first < h->first || last > h->last || first > last) return BLOCK_RANGE;
            int scratch = !memcmp(entry, scratch_type, 16) && !le64(entry+48) &&
                          disk->count == 4096 && !i && !off && first == 2048 && last == 2049;
            int rc = add(table, (i*512+off)/h->stride + 1, first, last-first+1, scratch);
            if (rc) return rc;
            Partition* part = &table->entries[table->used-1];
            part->fat_test =
                !memcmp(entry, fat_type, 16) && !le64(entry+48) && disk->count == 75776 &&
                !i && !off && first == 2048 && last == 73727;
            part->root = part->fat_test && !memcmp(entry+56,root_name,sizeof(root_name));
            part->home = part->fat_test && !memcmp(entry+56,home_name,sizeof(home_name));
            memcpy(guids[table->used-1], entry+16, 16);
        }
    }
    return ~crc == h->crc ? BLOCK_OK : BLOCK_INVALID;
}

static int scan(const BlockDevice* disk, PartitionTable* table) {
    UINT8 buf[512];
    if (sector(disk, 0, buf)) return BLOCK_IO;
    if (buf[510] != 0x55 || buf[511] != 0xaa) return BLOCK_OK;
    int protective = 0;
    for (unsigned i = 0; i < 4; i++) {
        const UINT8* p = buf + 446 + i*16;
        UINT32 type = p[4];
        if (!type) continue;
        UINT64 first = le32(p+8), count = le32(p+12);
        if ((p[0] && p[0] != 0x80) || !first || !count ||
            first >= disk->count || count > disk->count-first) return BLOCK_RANGE;
        if (type == 0xee) {
            if (protective || first != 1 || count != (disk->count-1 > 0xffffffffU ?
                0xffffffffU : disk->count-1)) return BLOCK_INVALID;
            protective = 1;
            continue;
        }
        // Extended chains and hybrid MBRs are outside the preview.
        if (type == 5 || type == 0x0f || type == 0x85) return BLOCK_INVALID;
        int rc = add(table, i+1, first, count, 0);
        if (rc) return rc;
    }
    if (!protective) {
        if (table->used) table->scheme = PART_MBR;
        return BLOCK_OK;
    }
    if (table->used) return BLOCK_INVALID;
    Header a, b;
    PartitionTable other = {0};
    int left = gpt(disk, 0, &a, table);
    int right = gpt(disk, 1, &b, &other);
    if (left && right) return left;
    if (!left && !right && (a.first != b.first || a.last != b.last || a.count != b.count ||
        a.stride != b.stride || a.crc != b.crc || memcmp(a.guid, b.guid, 16))) return BLOCK_INVALID;
    if (left) *table = other;
    if (left || right) table->scheme = PART_GPT_RECOVERED;
    if (left || right || table->used != 1)
        for (UINT32 i = 0; i < table->used; i++) {
            table->entries[i].scratch = 0;
            table->entries[i].fat_test = 0;
            table->entries[i].home = 0;
            table->entries[i].root = 0;
        }
    return BLOCK_OK;
}

int partition_scan(const BlockDevice* disk, PartitionTable* out) {
    if (!out) return BLOCK_INVALID;
    *out = (PartitionTable){0};
    if (!disk || disk->size != 512 || !disk->count) return BLOCK_INVALID;
    int rc = scan(disk, out);
    if (rc) *out = (PartitionTable){0};
    return rc;
}
