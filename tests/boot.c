// Run the actual freestanding ELF and FAT readers against synthetic media.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/boot/common/virt.h"

static void test_placement(void) {
    MemoryDescriptor map[] = {
        {0x00101000, 512, MEM_USABLE, 0},
        {0x00400000, 512, MEM_RESERVED, 0},
        {0x00600000, 2048, MEM_USABLE, 0},
        {~4095ULL, 2, MEM_USABLE, 0}
    };
    assert(boot_find_space(map, 4, 4096, 4096, 0x00601000) == 0x00601000);
    assert(boot_find_space(map, 4, 4096, 4096, 0x00400000) == 0x00101000);
    assert(boot_find_space(map, 4, 0x200000, 0x200000, 0) == 0x00600000);
    assert(!boot_find_space(map, 4, 0x800001, 4096, 0));
    assert(!boot_find_space(map + 3, 1, 4096, 4096, 0));

    UINT8 data[1024] = {0}, out[512];
    BootRamDisk disk = {data, 2};
    data[512] = 123;
    assert(boot_ram_read(&disk, 1, 1, out) && out[0] == 123);
    assert(!boot_ram_read(&disk, 1, 2, out));
    assert(!boot_ram_read(&disk, ~0U, 1, out));
}

typedef struct {
    UINT8 *data;
    UINT32 length, bytes, reads, largest;
} Media;

static int read_file(void *ctx, UINT64 offset, void *out, UINT32 n) {
    Media *m = ctx;
    if (offset > m->length || n > m->length - offset) return 0;
    memcpy(out, m->data + offset, n);
    m->bytes += n;
    ++m->reads;
    if (n > m->largest) m->largest = n;
    return 1;
}

static int sectors(void *ctx, UINT32 lba, UINT32 count, void *out) {
    return read_file(ctx, lba * 512ULL, out, count * 512);
}

static void test_elf(void) {
    struct {
        Elf64_Ehdr header;
        Elf64_Phdr ph[19];
        UINT8 data[2048];
    } image = {0};
    Media media = {(UINT8 *)&image, sizeof(image), 0, 0, 0};
    BootReader file = {&media, read_file, sizeof(image)};
    BootPlan plan;
    Elf64_Ehdr *h = &image.header;
    const UINT64 base = BOOT_KERNEL_BASE + 0x200000;
    memcpy(h->e_ident, "\177ELF\2\1\1", 7);
    h->e_type = ET_EXEC;
    h->e_machine = EM_X86_64;
    h->e_version = EV_CURRENT;
    h->e_ehsize = h->e_phoff = sizeof(*h);
    h->e_phentsize = sizeof(Elf64_Phdr);
    h->e_phnum = 19;
    h->e_entry = base;
    UINT32 offset = sizeof(*h) + sizeof(image.ph);
    UINT8 buf[4098];
    memset(buf, 0xCC, sizeof(buf));
    for (UINT32 i = 0; i < 19; ++i) {
        image.ph[i] = (Elf64_Phdr){PT_LOAD, PF_R | PF_X, offset + i, base + i * 64, 0, 1, 21, 1};
        image.data[i] = i + 1;
    }
    assert(boot_plan(&file, EM_X86_64, &plan));
    assert(plan.base == base && plan.end - base == 4096);
    assert(!boot_load(&file, &plan, buf + 1, 4095) && buf[1] == 0xCC);
    assert(boot_load(&file, &plan, buf + 1, 4096));
    for (UINT32 i = 0; i < 4096; ++i)
        assert(buf[i + 1] == ((i % 64 || i / 64 >= 19) ? 0 : i / 64 + 1));
    assert(buf[0] == 0xCC && buf[4097] == 0xCC);
    assert(media.bytes == sizeof(*h) + 2 * sizeof(image.ph) + 19);
    assert(!boot_plan(&file, EM_AARCH64, &plan));
    // Changed metadata on a second pass must never expand the allocation.
    image.ph[18].p_vaddr = base + 4096;
    assert(!boot_load(&file, &plan, buf + 1, 4096) && buf[4097] == 0xCC);
    image.ph[18].p_vaddr = base + 18 * 64;
    h->e_entry = base + 1;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    h->e_entry = base;
    image.ph[0].p_flags = PF_R;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    image.ph[0].p_flags |= PF_X;
    image.ph[1].p_vaddr = base + 20;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    image.ph[1].p_vaddr = base + 64;
    image.ph[18].p_memsz = ~0ULL;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    image.ph[18].p_memsz = 0;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    image.ph[18].p_memsz = 1;
    image.ph[18].p_offset = ~0ULL;
    assert(!boot_plan(&file, EM_X86_64, &plan));
    image.ph[18].p_offset = offset;
    h->e_phoff = ~0ULL - 16;
    assert(!boot_plan(&file, EM_X86_64, &plan));
}

// The three boot targets all use little-endian disk encoding.
static void put32(UINT8 *p, UINT32 n) {
    for (unsigned i = 0; i < 4; ++i) p[i] = (UINT8)(n >> (8 * i));
}

static void test_fat(void) {
    enum { N = 1200, DATA = 11, FIRST = 1030, COUNT = 65 };
    static UINT8 disk[(N + 1) * 512], output[COUNT * 512];
    UINT8 *b = disk + 512, *fat = b + 512, *root = b + DATA * 512;
    Media m = {disk, sizeof(disk), 0, 0, 0};
    BootReader file;
    BootFat volume;
    disk[510] = b[510] = 0x55;
    disk[511] = b[511] = 0xAA;
    put32(disk + 454, 1);
    put32(disk + 458, N);
    b[12] = 2;
    b[13] = b[14] = b[16] = 1;
    put32(b + 32, N);
    put32(b + 36, DATA - 1);
    put32(b + 44, 2);
    // More than 1024 root clusters before the live short entry.
    memset(root, 0xE5, 1025 * 512);
    for (unsigned i = 2; i < 1027; ++i) put32(fat + i * 4, i + 1);
    put32(fat + 1027 * 4, 0x0FFFFFFF);
    UINT8 *entry = root + 1025 * 512;
    memcpy(entry, "KRNL64  ELF", 11);
    put32(entry + 26, FIRST);
    put32(entry + 28, sizeof(output));
    for (unsigned i = 0; i < COUNT; ++i) {
        put32(fat + 4 * (FIRST + i), i + 1 == COUNT ? 0x0FFFFFFF : FIRST + i + 1);
        memset(root + (FIRST + i - 2) * 512, i, 512);
    }
    assert(fat_open(&volume, sectors, &m, N + 1, &file));
    UINT32 before = m.reads;
    assert(fat_read(&volume, 0, output, sizeof(output)));
    assert(m.reads == before + 1 && m.largest == sizeof(output));
    assert(!fat_read(&volume, sizeof(output), output, 1));
    assert(!fat_read(&volume, ~0ULL, output, 1));
    // More fragments than the extent cache. Exercise both seek directions.
    for (unsigned i = 0; i < COUNT; ++i) {
        UINT32 cluster = FIRST + i * 2;
        put32(fat + 4 * cluster, i + 1 == COUNT ? 0x0FFFFFFF : cluster + 2);
        memset(root + (cluster - 2) * 512, i, 512);
    }
    assert(fat_open(&volume, sectors, &m, N + 1, &file));
    assert(fat_read(&volume, 511, output, sizeof(output) - 511));
    for (unsigned i = 0; i < sizeof(output) - 511; ++i) assert(output[i] == (i + 511) / 512);
    assert(fat_read(&volume, 40 * 512 + 4, output, 1) && output[0] == 40);
    put32(fat + FIRST * 4, FIRST);
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    put32(fat + FIRST * 4, 0x0FFFFFFF);
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    put32(fat + FIRST * 4, 0x0FFFFFF7);
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    put32(fat + 8, 2);
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    b[16] = 0;
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    b[16] = 1;
    put32(b + 36, ~0U);
    assert(!fat_open(&volume, sectors, &m, N + 1, &file));
    assert(!fat_open(&volume, sectors, &m, N, &file));
}

static void measure(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f && !fseek(f, 0, SEEK_END));
    long len = ftell(f);
    assert(len >= (long)sizeof(Elf64_Ehdr) && len <= 0xFFFFFFFFLL);
    rewind(f);
    Media m = {malloc(len), (UINT32)len, 0, 0, 0};
    assert(m.data && fread(m.data, 1, len, f) == (size_t)len);
    fclose(f);
    BootReader file = {&m, read_file, m.length};
    BootPlan plan;
    assert(boot_plan(&file, ((Elf64_Ehdr *)m.data)->e_machine, &plan));
    UINT32 size = (UINT32)(plan.end - plan.base);
    UINT8 *dst = malloc(size);
    assert(dst && boot_load(&file, &plan, dst, size));
    printf("Boot ELF %s requested %u of %u bytes in %u reads, mapped %u bytes\n",
           path, m.bytes, m.length, m.reads, size);
    free(dst);
    free(m.data);
}

// Model stage 2's 127-sector EDD requests on the real BIOS image. LBA 0
// is already resident. Count root and FAT reads as well as payload reads.
typedef struct {
    FILE *disk;
    UINT32 calls, sectors;
} BiosDisk;

static int disk_read(void *ctx, UINT32 lba, UINT32 count, void *dst) {
    BiosDisk *disk = ctx;
    if (lba) {
        disk->calls += (count + 126) / 127;
        disk->sectors += count;
    }
    return !fseek(disk->disk, (long)lba * 512, SEEK_SET) &&
           fread(dst, 512, count, disk->disk) == count;
}

static void measure_bios(const char *path) {
    BiosDisk disk = {fopen(path, "rb"), 0, 0};
    assert(disk.disk && !fseek(disk.disk, 0, SEEK_END));
    long len = ftell(disk.disk);
    assert(len > 0 && len % 512 == 0);
    BootFat fat;
    BootReader file;
    BootPlan plan;
    assert(fat_open(&fat, disk_read, &disk, (UINT32)(len / 512), &file));
    assert(boot_plan(&file, EM_X86_64, &plan));
    UINT32 size = (UINT32)(plan.end - plan.base);
    UINT8 *dst = malloc(size);
    assert(dst && boot_load(&file, &plan, dst, size));
    printf("BIOS stage 2 model used %u EDD reads for %u sectors, whole ELF alone is %llu sectors\n",
           disk.calls, disk.sectors, (file.size + 511) / 512);
    free(dst);
    fclose(disk.disk);
}

int main(int argc, char **argv) {
    test_placement();
    test_elf();
    test_fat();
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--bios")) {
            ++i;
            assert(i < argc);
            measure_bios(argv[i]);
        } else measure(argv[i]);
    }
    puts("Boot ELF and FAT32 tests passed");
}
