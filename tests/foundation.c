// Compile the kernel implementations directly. Replace only hardware I/O.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <arch/cpu.h>
#include <mm/vmm.h>
#include <arch/time.h>
#include <lib/console.h>
#include <lib/klog.h>
#include <lib/kprintf.h>
#include <drivers/block/block.h>
#include <drivers/core/device.h>
#include <drivers/bus/discovery.h>

static UINT64 enabled = 1;
static char output[32768];
static size_t used;

UINT64 arch_irq_save(void) { UINT64 old = enabled; enabled = 0; return old; }
void arch_irq_restore(UINT64 old) { enabled = old; }
UINT64 time_get_ms(void) { return 73; }
void console_putc(char c) {
    assert(!enabled && used+1 < sizeof(output));
    output[used++] = c;
    output[used] = 0;
}
void console_puts(const char* s) { while (*s) console_putc(*s++); }

// Model the console consuming SGR sequences. The ring must stay plain text.
static void expect_log(const char* line) {
    for (const char* s = output; *s;) {
        if (*s != '\033') {
            assert(*line && *line++ == *s++);
            continue;
        }
        assert(*++s == '[');
        ++s;
        while ((*s >= '0' && *s <= '9') || *s == ';') ++s;
        assert(*s++ == 'm');
    }
    assert(!*line && enabled);
}

static void logging(void) {
    char text[KLOG_CAPACITY+1];
    kprintf("%05d %llx %%", -42, 0xabULL);
    assert(enabled && !strcmp(output, "-0042 ab %"));
    used = 0;
    assert(kformat(text, 4, "%s", "long") == 3 && !strcmp(text, "lon"));
    assert(kformat(text, 1, "%c", 'x') == 0 && !*text);
    assert(kformat(text, sizeof(text), "%lld", -9223372036854775807LL-1) == 20);
    assert(!strcmp(text, "-9223372036854775808"));
    klog_debug("test", "hidden");
    assert(!used && enabled);
    klog_info("test", "message\n");
    expect_log("[73 ms] [INFO] [test] message\n");
    size_t plain = klog_snapshot(text, sizeof(text)-1, LOG_INFO);
    text[plain] = 0;
    assert(!strcmp(text, "[73 ms] [INFO] [test] message\n"));
    assert(!klog_set_level(LOG_LEVELS) && klog_set_level(LOG_ERROR));
    klog_warn("test", "filtered");
    assert(!strstr(output, "filtered"));
    assert(!klog_snapshot(text, 5, LOG_DEBUG));
    char big[512];
    memset(big, 'b', sizeof(big));
    big[sizeof(big)-1] = 0;
    klog_error("test", "%s", big);
    size_t n = klog_snapshot(text, sizeof(text), LOG_ERROR);
    assert(n == KLOG_LINE-1 && text[n-1] == '\n');
    for (unsigned i = 0; i < KLOG_RECORDS+3; i++) klog_debug("ring", "row %u", i);
    n = klog_snapshot(text, KLOG_CAPACITY, LOG_DEBUG);
    text[n] = 0;
    assert(strstr(text, "row 3\n") && !strstr(text, "row 2\n") && !strstr(text, "hidden"));
    unsigned lines = 0;
    for (size_t i = 0; i < n; i++) lines += text[i] == '\n';
    assert(lines == KLOG_RECORDS && !klog_snapshot(text, sizeof(text), LOG_INFO));
    used = 0;
    klog_dump(LOG_DEBUG, 1);
    expect_log("[73 ms] [DEBUG] [ring] row 66\n");
}

static void blocks(void) {
    assert(ramdisk_init());
    const BlockDevice* b = device_at(0)->block;
    UINT8 data[1024], check[1024];
    memset(data, 0x7f, sizeof(data));
    assert(!block_write(b, 1, 2, data, sizeof(data)));
    assert(!block_read(b, 1, 2, check, sizeof(check)));
    assert(!memcmp(data, check, sizeof(data)));
    assert(block_read(b, 1, 2, check, 1023) == BLOCK_RANGE);
    assert(block_read(b, 0, 0, check, 10) == BLOCK_INVALID);
    assert(block_write(b, ~0ULL, 2, data, 1024) == BLOCK_RANGE);
    assert(block_write(b, b->count-1, 2, data, 1024) == BLOCK_RANGE);
    BlockDevice copy = *b;
    copy.write = 0;
    assert(block_write(&copy, 0, 1, data, 512) == BLOCK_READ_ONLY);
    copy.count = ~0ULL;
    assert(block_read(&copy, ~0ULL - 1, 2, check, 1024) == BLOCK_RANGE);
}

static int removed;
static int match(const Device* d) { return d->virtio_type == 2; }
static int reject(Device* d) { (void)d; return -6; }
static int bind(Device* d) { (void)d; return 0; }
static void detach(Device* d) { assert(d->driver); removed++; }
static UINT32 config(UINT16 bdf, UINT8 off) {
    // Multifunction device, bridge to bus 2 and a loop back to bus 2.
    if (bdf == 8) return off == 0 ? 0x10411af4 : off == 12 ? 0x800000 : 0;
    if (bdf == 9 || bdf == 0x200)
        return off == 0 ? 0x12348086 : off == 8 ? 0x06040000 :
               off == 12 ? 0x10000 : off == 0x18 ? 0x20200 : 0;
    if (bdf == 0x208) return off == 0 ? 0x10421af4 : off == 16 ? 0xdead0000 : 0;
    return ~0U;
}

// Model the register windows at the last slot of each direct-boot board.
// AArch64 has eight transports per page, RISC-V has one.
static UINT64 mapped[8];
static UINT64 board_offset;
static unsigned mappings;
UINT64 vmm_virt_to_phys(UINT64 va) {
    for (unsigned i = 0; i < mappings; i++)
        if (mapped[i] == va) return va - board_offset;
    return 0;
}
int vmm_map_page(UINT64 va, UINT64 pa, UINT64 flags) {
    assert(mappings < 8 && va == board_offset + pa && !(va & 4095));
    assert((flags & VMM_FLAG_DEVICE) && !(flags & (VMM_FLAG_EXEC | VMM_FLAG_USER | VMM_FLAG_WRITE)));
    mapped[mappings++] = va;
    return 1;
}

static void board_test(const VirtLayout* board, unsigned pages) {
    _Alignas(4096) UINT32 mmio[8 * 1024];
    memset(mmio, 0, sizeof(mmio));
    mappings = 0;
    board_offset = (UINT64)mmio - board->base;
    BootInfo boot = { .HhdmOffset = board_offset, .RuntimeServices = 1 };
    UINT32 before = device_count();
    for (unsigned i = 0; i < board->count; i++) {
        UINT32* regs = mmio + (i*board->stride)/4;
        regs[0] = 0x74726976;
        regs[1] = 2;
        if (i+1 == board->count) regs[2] = 2;
    }
    virt_discover(&boot, board);
    assert(!mappings && device_count() == before);
    boot.RuntimeServices = 0;
    boot.DtbAddress = 0x2000;
    virt_discover(&boot, board);
    assert(!mappings && device_count() == before);
    boot.DtbAddress = 0;
    virt_discover(&boot, board);
    assert(mappings == pages && device_count() == before+1);
    assert(device_at(before)->address == board->base + board->stride*(board->count-1));
    assert(device_at(before)->virtio_type == 2);
}

static void discovery(void) {
    static const Driver bad = { "bad", match, reject, 0 };
    static const Driver good = { "good", match, bind, detach };
    assert(!driver_register(&bad));
    assert(driver_register(&bad) == DEV_DUPLICATE);
    assert(!pci_enumerate(config) && device_count() == 5);
    const Device* d = device_at(4);
    assert(!d->driver && d->probe_error == -6 && d->address == 0x208);
    assert(d->bars[0] == 0xdead0000 && d->virtio_type == 2);
    assert(virtio_pci_type(0x1af4, 0x1001) == 2 && !virtio_pci_type(1, 0x1042));
    assert(!driver_register(&good) && d->driver == &good && !d->probe_error);
    assert(!virtio_mmio_register(0x1000, 512, 0x74726976, 2, 0, 1));
    assert(virtio_mmio_register(0x1000, 512, 0, 2, 2, 1) == DEV_INVALID);
    assert(virtio_mmio_register(0x1000, 512, 0x74726976, 3, 2, 1) == DEV_INVALID);
    assert(!virtio_mmio_register(0x1000, 512, 0x74726976, 2, 2, 1));
    assert(virtio_mmio_register(0x1100, 512, 0x74726976, 1, 2, 1) == DEV_DUPLICATE);
    assert(device_at(5)->driver == &good && !device_at(6));
    assert(!driver_unregister(&good) && removed == 2 && !d->driver);
    assert(driver_unregister(&good) == DEV_MISSING);
    char text[DEVICE_CAPACITY];
    assert(devices_snapshot(text, sizeof(text)) > 0);
    assert(strstr(text, "ram0 driver=ramdisk") && strstr(text, "pci 02:01.0 1af4:1042"));
    assert(strstr(text, "mmio 0x1000") && strstr(text, "driver=failed"));
    board_test(&virt_arm64, 4);
    board_test(&virt_rv64, 8);
}

static void device_limit(void) {
    Device extra = { .name = "fixture", .bus = BUS_PLATFORM };
    for (unsigned i = device_count(); i < DEVICE_MAX; i++) {
        extra.address = i;
        assert(!device_register(&extra));
    }
    extra.address = DEVICE_MAX;
    assert(device_register(&extra) == DEV_FULL);
}

static void sum_fix(UINT8* p, unsigned len, unsigned index) {
    p[index] = 0;
    UINT8 sum = 0;
    for (unsigned i = 0; i < len; i++) sum += p[i];
    p[index] = (UINT8)-sum;
}

static void acpi(void) {
    UINT8 blob[36] = "RSD PTR ";
    UINT64 addr;
    UINT32 width;
    blob[17] = 16;
    sum_fix(blob, 20, 8);
    assert(acpi_root(blob, 20, &addr, &width) && addr == 4096 && width == 4);
    blob[15] = 2;
    blob[20] = 36;
    blob[28] = 1;
    sum_fix(blob, 20, 8);
    sum_fix(blob, 36, 32);
    assert(acpi_root(blob, 36, &addr, &width) && addr == 1ULL<<32 && width == 8);
    assert(!acpi_root(blob, 35, &addr, &width));
    blob[33]++;
    assert(!acpi_root(blob, 36, &addr, &width));
    UINT8 xsdt[44] = "XSDT";
    xsdt[4] = sizeof(xsdt);
    sum_fix(xsdt, sizeof(xsdt), 9);
    assert(acpi_table(xsdt, 44, "XSDT") && !acpi_table(xsdt, 43, "XSDT"));
    xsdt[43]++;
    assert(!acpi_table(xsdt, 44, "XSDT"));
}

static void be(UINT8* p, UINT32 v) {
    p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}

static void fdt(void) {
    UINT8 p[256] = {0};
    TransportList list;
    const char strings[] = "compatible\0reg\0status";
    // Root defaults to two address cells and one size cell.
    be(p, 0xd00dfeed); be(p+8, 56); be(p+16, 40); be(p+20, 17); be(p+24, 16);
    be(p+56, 1); be(p+64, 1); memcpy(p+68, "v", 2);
    be(p+72, 3); be(p+76, 12); memcpy(p+84, "virtio,mmio", 12);
    be(p+96, 3); be(p+100, 12); be(p+104, 11);
    be(p+112, 0xa000000); be(p+116, 0x200);
    be(p+120, 3); be(p+124, 5); be(p+128, 15); memcpy(p+132, "okay", 5);
    be(p+140, 2); be(p+144, 2); be(p+148, 9);
    be(p+12, 152); be(p+32, sizeof(strings)); be(p+36, 152-56);
    memcpy(p+152, strings, sizeof(strings));
    size_t n = 152 + sizeof(strings);
    be(p+4, n);
    for (size_t i = 0; i < n; i++) assert(!fdt_virtio(p, i, &list));
    assert(fdt_virtio(p, n, &list) && list.count == 1);
    assert(list.ranges[0].addr == 0xa000000 && list.ranges[0].length == 512);
    // With UEFI, map only transports named by the DTB. Use the first
    // simulated page for the device and the second for the firmware blob.
    _Alignas(4096) UINT32 model[2048] = {0x74726976,2,2,0};
    memcpy(model+1024,p,n);
    board_offset = (UINT64)model - virt_arm64.base;
    BootInfo boot = { .RuntimeServices = 1, .HhdmOffset = board_offset,
                      .DtbAddress = virt_arm64.base + 4096 };
    mappings = 1;
    mapped[0] = (UINT64)(model+1024);
    UINT32 before = device_count();
    virt_discover(&boot,&virt_arm64);
    assert(mappings == 2 && mapped[1] == (UINT64)model);
    assert(device_count() == before+1 && device_at(before)->address == virt_arm64.base);

    memcpy(p+132, "fail", 5);
    assert(fdt_virtio(p, n, &list) && !list.count);
    be(p+104, ~0U);
    assert(!fdt_virtio(p, n, &list));
    be(p+104, 11); be(p+100, ~0U);
    assert(!fdt_virtio(p, n, &list));
    be(p+100, 12); be(p+144, 4);
    assert(!fdt_virtio(p, n, &list));
}

int main(void) {
    logging();
    blocks();
    discovery();
    acpi();
    fdt();
    device_limit();
    puts("Kernel foundation tests passed");
    return 0;
}
