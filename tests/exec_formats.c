// Host tests for the same byte-level probes and PE planner used in jOS.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <compat/windows/pe64.h>
#include <winrt.h>

static void put32(UINT8* p, UINT32 value) {
    for (unsigned i = 0; i < 4; i++) p[i] = (UINT8)(value >> (8 * i));
}

static void formats(void) {
    UINT8 header[1024] = {0};
    assert(image_probe(0, 0).format == IMAGE_UNKNOWN);
    memcpy(header, "\177ELF\2\1", 6);
    header[18] = 243;
    assert(image_probe(header, 64).format == IMAGE_ELF64);
    assert(image_probe(header, 64).cpu == CPU_RV64);

    put32(header, 0xfeedfacf);
    put32(header + 4, 0x0100000c);
    assert(image_probe(header, 32).format == IMAGE_MACH64);
    assert(image_probe(header, 32).cpu == CPU_ARM64);
    put32(header, 0xcffaedfe);
    put32(header + 4, 0x07000001);
    assert(image_probe(header, 32).cpu == CPU_X64);
    put32(header, 0xbebafeca);
    put32(header + 4, 0x01000000);
    put32(header + 8, 0x07000001);
    assert(image_probe(header, 28).format == IMAGE_MACH_FAT);
    assert(image_probe(header, 27).format == IMAGE_UNKNOWN);
    put32(header, 0xbfbafeca);
    assert(image_probe(header, 40).format == IMAGE_MACH_FAT);

    memset(header, 0, sizeof(header));
    memcpy(header, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8);
    put32(header + 28, 0x0009fffe);
    header[512 + 66] = 5;
    assert(image_probe(header, sizeof(header)).format == IMAGE_COMPOUND);
    put32(header + 512 + 80, 0x000c1084);
    header[512 + 88] = 0xc0;
    header[512 + 95] = 0x46;
    assert(image_probe(header, sizeof(header)).format == IMAGE_INSTALLER);
    assert(image_probe(header, 512).format == IMAGE_COMPOUND);
}

static void planning(void) {
    // Metadata only. The .text and import sections each occupy one file block.
    UINT8 file[1536] = {0};
    UINT8* coff = file + 132;
    UINT8* opt = coff + 20;
    UINT8* code = opt + 240;
    UINT8* idata = code + 40;
    UINT8* desc = file + 1024;
    PePlan p;
    memcpy(file, "MZ", 2);
    put32(file + 60, 128);
    memcpy(file + 128, "PE", 2);
    put32(coff, 0x00028664);
    put32(coff + 16, 0x000200f0);
    put32(opt, 0x20b);
    put32(opt + 16, 0x1000);
    put32(opt + 24, 0x400000);
    put32(opt + 32, 4096);
    put32(opt + 36, 512);
    put32(opt + 56, 0x3000);
    put32(opt + 60, 512);
    put32(opt + 68, 3);
    put32(opt + 108, 16);
    put32(opt + 120, 0x2000);
    put32(opt + 124, 40);
    put32(code + 8, 4);
    put32(code + 12, 0x1000);
    put32(code + 16, 512);
    put32(code + 20, 512);
    put32(code + 36, PE_EXEC);
    put32(idata + 8, 512);
    put32(idata + 12, 0x2000);
    put32(idata + 16, 512);
    put32(idata + 20, 1024);
    put32(desc, 0x2040);
    put32(desc + 12, 0x2080);
    put32(desc + 16, 0x2060);
    put32(desc + 64, 0x20a0);
    memcpy(desc + 128, "KeRnEl32.dll", 13);
    memcpy(desc + 162, "WriteFile", 10);

    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_OK);
    assert(p.entry == 4096 && p.bindings == 1 && p.imports[0].rva == 0x2060);
    assert(pe64_plan(file, sizeof(file), CPU_RV64, &p) == EXEC_ERR_ARCH);
    for (size_t i = 0; i < sizeof(file); i++)
        assert(pe64_plan(file, i, CPU_X64, &p) != EXEC_OK);
    put32(coff, 0x0002aa64);
    assert(pe64_plan(file, sizeof(file), CPU_ARM64, &p) == EXEC_OK);
    put32(coff, 0x00028664);
    put32(code + 36, PE_EXEC | PE_WRITE);
    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_ERR_PERM);
    put32(code + 36, PE_EXEC);
    put32(opt + 24, WINRT_BASE);
    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_ERR_RANGE);
    put32(opt + 24, 0x400000);
    put32(opt + 16, 0x2000);
    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_ERR_FORMAT);
    put32(opt + 16, 0x1000);
    desc[162] = 'Z';
    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_ERR_RUNTIME);
    desc[162] = 'W';
    put32(desc + 16, 0x1000);
    assert(pe64_plan(file, sizeof(file), CPU_X64, &p) == EXEC_ERR_RANGE);
    put32(opt, 0x10b);
    assert(image_probe(file, sizeof(file)).format == IMAGE_PE32);
    put32(file + 60, 0xffffffffU);
    assert(image_probe(file, sizeof(file)).format == IMAGE_UNKNOWN);
}

static void probe_file(const char* path, ImageCPU cpu) {
    FILE* f = fopen(path, "rb");
    assert(f && fseek(f, 0, SEEK_END) == 0);
    long n = ftell(f);
    assert(n > 0 && (UINT64)n <= EXEC_MAX_FILE_SIZE);
    rewind(f);
    UINT8* data = malloc((size_t)n);
    assert(data && fread(data, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    PePlan plan;
    int rc = pe64_plan(data, n, cpu, &plan);
    if (rc) fprintf(stderr, "%s rejected by PE planner (%d)\n", path, rc);
    assert(rc == EXEC_OK && plan.bindings == 6);
    free(data);
}

int main(int argc, char** argv) {
    formats();
    planning();
    if (argc > 1) probe_file(argv[1], CPU_X64);
    if (argc > 2) probe_file(argv[2], CPU_ARM64);
    puts("Executable format and PE planner tests passed");
    return 0;
}
