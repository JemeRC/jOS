// File: ./src/kernel/kernel.c
// ==============================================================================
// jOS Kernel Entry Point & Bring-Up Self-Tests
// Target:      Architecture-agnostic (x86_64, AArch64, RISC-V 64)
// Description: Orchestrates early kernel initialization in two phases:
//                1. _start() runs on the bootloader's temporary stack/mappings
//                   to validate BootInfo, bring up console/CPU/PMM, dump the
//                   memory map, smoke-test physical allocation, and call vmm_init().
//                2. kernel_main() runs on the new guarded higher-half stack
//                   under strict page permissions to verify VMM invariants,
//                   string/memory primitives, IRQ dispatch, kernel heap,
//                   hardware timer IRQs, and cooperative/preemptive scheduling.
// ==============================================================================

#include <arch/capabilities.h>
#include <bootinfo.h>

#include <arch/cpu.h>
#include <arch/irq.h>
#include <arch/time.h>

#include <sched/task.h>

#include <sync/sync.h>

#include <drivers/fb.h>
#include <drivers/input.h>

#include <shell/jShell.h>

#include <fs/vfs.h>
#include <fs/tmpfs.h>
#include <fs/devfs.h>
#include <fs/block_nodes.h>

#include <mm/pmm.h>
#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/kheap.h>

#include <lib/panic.h>
#include <lib/console.h>
#include <lib/kprintf.h>
#include <lib/klog.h>
#include <drivers/core/device.h>
#include <lib/string.h>

#include <syscall/syscall.h>

#include <exec/elf64.h>


// ==============================================================================
// 0. ARCHITECTURE IDENTIFICATION, LINKER SYMBOLS & PERSISTENT BOOT STATE
// ==============================================================================


// Linker-exported section boundaries: _text_start verifies VMM translation
// against KernelPhysicalBase; _rodata_start verifies .rodata is mapped and is
// kept handy for the commented-out read-only protection fault test below.
extern char _text_start[];
extern char _rodata_start[];

// Kernel-owned copy of BootInfo stored inside .bss (higher-half RW+NX). Copying
// it before calling vmm_init() guarantees kernel_main() stays safe even after
// the bootloader's temporary stack and low identity mappings are discarded.
static BootInfo g_boot_info;


// ==============================================================================
// 1. MEMORY MAP FORMATTING HELPER
// ==============================================================================

// Converts a numeric MemoryDescriptor.Type enum value into a printable label.
static const char* mem_type_str(UINT32 type) {
    switch (type) {
        case MEM_USABLE:       return "USABLE";
        case MEM_RESERVED:     return "RESERVED";
        case MEM_ACPI_RECLAIM: return "ACPI_RECLAIM";
        case MEM_ACPI_NVS:     return "ACPI_NVS";
        case MEM_BAD_MEMORY:   return "BAD_MEMORY";
        case MEM_BOOTLOADER:   return "BOOTLOADER";
        case MEM_KERNEL:       return "KERNEL";
        default:               return "UNKNOWN";
    }
}


// ==============================================================================
// 2. STRING & MEMORY PRIMITIVES SELF-TESTS
// ==============================================================================

// Exercises freestanding mem* and str* routines including overlap handling,
// zero-length edge cases, bounded scans, and unsigned byte comparisons.
static void string_smoke_test(void) {
    // 1. memset: fill buffer with 0xAA, verify return pointer & all bytes
    UINT8 buf[32];
    void* ret = memset(buf, 0xAA, sizeof(buf));
    if (ret != buf) {
        PANIC("STRING test failed: memset returned wrong pointer");
    }
    for (size_t i = 0; i < sizeof(buf); i++) {
        if (buf[i] != 0xAAU) {
            PANIC("STRING test failed: memset mismatch at index %llu",
                  (unsigned long long)i);
        }
    }
    buf[0] = 0x55U;
    if (memset(buf, 0x00, 0) != buf || buf[0] != 0x55U) {
        PANIC("STRING test failed: memset(n=0) altered buffer or return pointer");
    }

    // 2. memcpy: non-overlapping forward copy & return value
    UINT8 src[16];
    UINT8 dst[16];
    for (size_t i = 0; i < sizeof(src); i++) {
        src[i] = (UINT8)(0x10U + i);
    }
    if (memcpy(dst, src, sizeof(src)) != dst) {
        PANIC("STRING test failed: memcpy returned wrong pointer");
    }
    if (memcmp(dst, src, sizeof(src)) != 0) {
        PANIC("STRING test failed: memcpy/memcmp mismatch");
    }

    // 3. memmove: overlapping backward (da > sa), forward (da < sa), same, n=0
    char ov[16];
    const char seed[] = "0123456789ABCDEF";
    memcpy(ov, seed, 16);

    if (memmove(ov + 4, ov, 12) != (ov + 4)) {
        PANIC("STRING test failed: memmove backward returned wrong pointer");
    }
    if (memcmp(ov, "01230123456789AB", 16) != 0) {
        PANIC("STRING test failed: memmove backward overlap corrupted data");
    }

    if (memmove(ov, ov + 4, 12) != ov) {
        PANIC("STRING test failed: memmove forward returned wrong pointer");
    }
    if (memcmp(ov, "0123456789AB89AB", 16) != 0) {
        PANIC("STRING test failed: memmove forward overlap corrupted data");
    }

    if (memmove(ov, ov, 16) != ov || memmove(ov, ov + 1, 0) != ov ||
        memcmp(ov, "0123456789AB89AB", 16) != 0) {
        PANIC("STRING test failed: memmove same/zero-length check failed");
    }

    // 4. memcmp: ordering and unsigned byte semantics (0x80 > 0x7F)
    UINT8 lo = 0x7FU;
    UINT8 hi = 0x80U;
    if (memcmp(&lo, &hi, 1) >= 0 || memcmp(&hi, &lo, 1) <= 0 || memcmp(&lo, &hi, 0) != 0) {
        PANIC("STRING test failed: memcmp signedness/length check failed");
    }

    // 5. strlen / strnlen (including non-NUL-terminated bounded array)
    const char non_term[4] = { 'A', 'B', 'C', 'D' };
    if (strlen("") != 0 || strlen("jOS") != 3) {
        PANIC("STRING test failed: strlen returned wrong length");
    }
    if (strnlen("jOS", 0) != 0 || strnlen("jOS", 2) != 2 ||
        strnlen("jOS", 10) != 3 || strnlen(non_term, 4) != 4) {
        PANIC("STRING test failed: strnlen returned wrong length");
    }

    // 6. strcmp / strncmp (prefix, length cap, early NUL, unsigned bytes)
    const char hi_str[] = { (char)0x80U, '\0' };
    const char lo_str[] = { (char)0x7FU, '\0' };
    if (strcmp("abc", "abc") != 0 || strcmp("abc", "abd") >= 0 ||
        strcmp("abd", "abc") <= 0 || strcmp("ab", "abc") >= 0 ||
        strcmp(hi_str, lo_str) <= 0) {
        PANIC("STRING test failed: strcmp check failed");
    }
    if (strncmp("jOS-kernel", "jOS-boot", 4) != 0 ||
        strncmp("jOS-kernel", "jOS-boot", 5) <= 0 ||
        strncmp("abc", "xyz", 0) != 0 ||
        strncmp("ab", "ab", 10) != 0 ||
        strncmp(lo_str, hi_str, 1) >= 0) {
        PANIC("STRING test failed: strncmp check failed");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("boot", "[OK] String/memory smoke test passed (mem*, str* OK)");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}


// ==============================================================================
// 3. IRQ DISPATCHER & MASK SAVE/RESTORE SELF-TESTS
// ==============================================================================

typedef struct IrqTestCtx {
    UINT32 last_irq;
    UINT64 calls;
} IrqTestCtx;

static void test_irq_handler(UINT32 irq, void* ctx) {
    IrqTestCtx* tc = (IrqTestCtx*)ctx;
    tc->last_irq = irq;
    tc->calls++;
}

// Verifies nested arch_irq_save()/arch_irq_restore() calls (keeping interrupts
// masked until GIC/PLIC/APIC are configured) and exercises irq_register(),
// duplicate rejection, dispatch counters, boundary slots, and unregistering.
static void irq_smoke_test(void) {
    // 1. Nested save/restore sanity check (do NOT call arch_enable_interrupts()
    //    or arch_wait_for_interrupt() before setting up APIC/GIC/PLIC + timer).
    UINT64 f0 = arch_irq_save();
    UINT64 f1 = arch_irq_save();
    arch_irq_restore(f1);
    arch_irq_restore(f0);

    // 2. Initialize dispatcher table and verify out-of-range / NULL guards
    irq_init();
    if (irq_register(IRQ_MAX_LINES, test_irq_handler, 0) != 0 ||
        irq_register(42U, 0, 0) != 0 ||
        irq_unregister(IRQ_MAX_LINES) != 0 ||
        irq_dispatch(IRQ_MAX_LINES) != 0 ||
        irq_dispatch(42U) != 0 ||
        irq_get_count(IRQ_MAX_LINES) != 0ULL) {
        PANIC("IRQ test failed: bounds/NULL/unregistered guard failed");
    }

    // 3. Register handler, reject duplicate registration, dispatch, check counts
    IrqTestCtx ctx = { 0U, 0ULL };
    if (!irq_register(42U, test_irq_handler, &ctx)) {
        PANIC("IRQ test failed: irq_register(42) failed");
    }
    if (irq_register(42U, test_irq_handler, &ctx) != 0) {
        PANIC("IRQ test failed: duplicate irq_register(42) was allowed");
    }
    if (!irq_dispatch(42U) || !irq_dispatch(42U)) {
        PANIC("IRQ test failed: irq_dispatch(42) returned 0");
    }
    if (ctx.last_irq != 42U || ctx.calls != 2ULL || irq_get_count(42U) != 2ULL) {
        PANIC("IRQ test failed: bad count/ctx (last=%u calls=%llu cnt=%llu)",
              ctx.last_irq,
              (unsigned long long)ctx.calls,
              (unsigned long long)irq_get_count(42U));
    }
    if (irq_dispatch(43U) != 0 || irq_get_count(43U) != 0ULL) {
        PANIC("IRQ test failed: adjacent unregistered slot 43 triggered");
    }

    // 4. Verify highest valid slot (IRQ_MAX_LINES - 1)
    UINT32 last_slot = IRQ_MAX_LINES - 1U;
    IrqTestCtx last_ctx = { 0U, 0ULL };
    if (!irq_register(last_slot, test_irq_handler, &last_ctx) ||
        !irq_dispatch(last_slot) ||
        last_ctx.last_irq != last_slot ||
        last_ctx.calls != 1ULL ||
        irq_get_count(last_slot) != 1ULL ||
        !irq_unregister(last_slot)) {
        PANIC("IRQ test failed: boundary slot %u failed", last_slot);
    }

    // 5. Unregister slot 42, confirm silence & counter reset, then test re-register
    if (!irq_unregister(42U) || irq_get_count(42U) != 0ULL || irq_dispatch(42U) != 0) {
        PANIC("IRQ test failed: irq_unregister(42) did not clear slot");
    }
    ctx.calls = 0ULL;
    if (!irq_register(42U, test_irq_handler, &ctx) ||
        !irq_dispatch(42U) ||
        ctx.calls != 1ULL ||
        !irq_unregister(42U)) {
        PANIC("IRQ test failed: re-register after unregister failed");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("irq", "[OK] IRQ dispatcher smoke test passed (save/restore, register, dispatch, bounds OK)");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}


// ==============================================================================
// 4. KERNEL HEAP SELF-TESTS
// ==============================================================================

// Exercises edge cases, 16-byte alignment, zeroing, krealloc (in-place grow,
// in-place shrink, and barrier-forced relocation), bidirectional coalescing,
// dynamic expansion past KHEAP_SHRINK_THRESHOLD, and PMM page reclamation.
static void kheap_smoke_test(void) {
    kheap_init();
    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("heap", "[OK] KHeap initialized");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    kheap_dump_stats();

    if (!kheap_validate()) {
        PANIC("KHEAP test failed: initial invariant check failed");
    }

    // 1. Edge cases and integer-overflow guards
    if (kmalloc(0) != 0 || kmalloc(0xFFFFFFFFFFFFFFFFULL) != 0) {
        PANIC("KHEAP test failed: kmalloc(0 / UINT64_MAX) returned non-NULL");
    }
    if (kcalloc(0, 8) != 0 || kcalloc(8, 0) != 0 || kcalloc(0xFFFFFFFFFFFFFFFFULL, 2) != 0) {
        PANIC("KHEAP test failed: kcalloc zero/overflow guard failed");
    }
    kfree(0); // Safe no-op

    // 2. Basic alloc, 16-byte alignment, and full zero checks for kzalloc/kcalloc
    UINT8* a  = (UINT8*)kmalloc(1);
    UINT8* b  = (UINT8*)kzalloc(128);
    UINT64* c = (UINT64*)kcalloc(16, sizeof(UINT64));
    if (!a || !b || !c) {
        PANIC("KHEAP test failed: basic allocation returned NULL");
    }
    if ((((UINT64)(unsigned long)a | (UINT64)(unsigned long)b | (UINT64)(unsigned long)c) & 0xFULL) != 0) {
        PANIC("KHEAP test failed: returned pointer is not 16-byte aligned");
    }

    volatile UINT8* b_v = b;
    for (UINT64 i = 0; i < 128; i++) {
        if (b_v[i] != 0) PANIC("KHEAP test failed: kzalloc returned non-zero byte at %llu", (unsigned long long)i);
    }
    volatile UINT64* c_v = c;
    for (UINT64 i = 0; i < 16; i++) {
        if (c_v[i] != 0) PANIC("KHEAP test failed: kcalloc returned non-zero entry at %llu", (unsigned long long)i);
    }
    ((volatile UINT8*)a)[0] = 0x5A;

    // 3. krealloc edge cases: NULL -> alloc, size 0 -> free
    UINT8* r = (UINT8*)krealloc(0, 24);
    if (!r || ((UINT64)(unsigned long)r & 0xFULL) != 0) {
        PANIC("KHEAP test failed: krealloc(NULL, 24) failed or unaligned");
    }
    if (krealloc(r, 0) != 0) {
        PANIC("KHEAP test failed: krealloc(ptr, 0) did not return NULL");
    }

    // 4. In-place krealloc grow (merging into free neighbor 'b') and shrink
    kfree(b);
    UINT8* a_orig = a;
    a = (UINT8*)krealloc(a, 96);
    if (!a || a != a_orig || ((volatile UINT8*)a)[0] != 0x5A) {
        PANIC("KHEAP test failed: krealloc in-place grow failed or lost data");
    }
    a = (UINT8*)krealloc(a, 16);
    if (!a || a != a_orig || ((volatile UINT8*)a)[0] != 0x5A) {
        PANIC("KHEAP test failed: krealloc in-place shrink failed or lost data");
    }
    kfree(a);
    kfree(c);

    // 5. Barrier-forced relocating krealloc (verifies payload copy & old free)
    UINT8* x       = (UINT8*)kmalloc(32);
    UINT8* barrier = (UINT8*)kmalloc(32);
    if (!x || !barrier) {
        PANIC("KHEAP test failed: relocate setup alloc failed");
    }
    volatile UINT8* x_v = x;
    for (UINT64 i = 0; i < 32; i++) {
        x_v[i] = (UINT8)(0x10U + i);
    }
    UINT8* x2 = (UINT8*)krealloc(x, 200);
    if (!x2 || x2 == x || ((UINT64)(unsigned long)x2 & 0xFULL) != 0) {
        PANIC("KHEAP test failed: relocating krealloc returned bad pointer");
    }
    volatile UINT8* x2_v = x2;
    for (UINT64 i = 0; i < 32; i++) {
        if (x2_v[i] != (UINT8)(0x10U + i)) {
            PANIC("KHEAP test failed: relocating krealloc corrupted byte %llu", (unsigned long long)i);
        }
    }
    kfree(x2);
    kfree(barrier);

    // 6. Deterministic bidirectional coalescing (prev + middle + next merge)
    //    'm_guard' isolates m1..m3 from the free tail. Three 64 B payloads plus
    //    two 48 B absorbed headers yield 288 B >= 256 B right at 'm1'.
    UINT8* m1      = (UINT8*)kmalloc(64);
    UINT8* m2      = (UINT8*)kmalloc(64);
    UINT8* m3      = (UINT8*)kmalloc(64);
    UINT8* m_guard = (UINT8*)kmalloc(64);
    if (!m1 || !m2 || !m3 || !m_guard) {
        PANIC("KHEAP test failed: coalescing setup alloc failed");
    }
    kfree(m1);
    kfree(m3);
    kfree(m2);
    if (!kheap_validate()) {
        PANIC("KHEAP test failed: invariant broken after bidirectional coalesce");
    }
    UINT8* merged = (UINT8*)kmalloc(256);
    if (merged != m1) {
        PANIC("KHEAP test failed: bidirectional coalesce did not reclaim m1 slot (%p != %p)",
              merged, m1);
    }
    kfree(merged);
    kfree(m_guard);

    // 7. Large expansion (> 256 KiB), readback, tail shrink & PMM return check
    UINT64 mapped_init = kheap_get_mapped_bytes();
    UINT64 big_size    = 320ULL * 1024ULL;
    UINT8* big         = (UINT8*)kmalloc(big_size);
    if (!big || ((UINT64)(unsigned long)big & 0xFULL) != 0) {
        PANIC("KHEAP test failed: large 320 KiB allocation failed");
    }
    UINT64 mapped_big     = kheap_get_mapped_bytes();
    UINT64 pmm_during_big = pmm_get_free_pages();

    volatile UINT8* big_v = big;
    big_v[0]              = 0xAA;
    big_v[big_size / 2]   = 0xCC;
    big_v[big_size - 1]   = 0x55;
    if (big_v[0] != 0xAA || big_v[big_size / 2] != 0xCC || big_v[big_size - 1] != 0x55) {
        PANIC("KHEAP test failed: large 320 KiB readback mismatch");
    }
    kfree(big);

    UINT64 pmm_after_shrink = pmm_get_free_pages();
    if (mapped_big <= mapped_init ||
        kheap_get_mapped_bytes() >= mapped_big ||
        pmm_after_shrink <= pmm_during_big) {
        PANIC("KHEAP test failed: expand/shrink check failed (init=%llu big=%llu after=%llu pmm %llu->%llu)",
              (unsigned long long)mapped_init,
              (unsigned long long)mapped_big,
              (unsigned long long)kheap_get_mapped_bytes(),
              (unsigned long long)pmm_during_big,
              (unsigned long long)pmm_after_shrink);
    }

    // 8. Final structural invariant and leak check
    if (!kheap_validate() || kheap_get_used_bytes() != 0) {
        PANIC("KHEAP test failed: final invariant check or leak (used=%llu)",
              (unsigned long long)kheap_get_used_bytes());
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("heap", "[OK] KHeap smoke test passed (align16, realloc, coalesce, grow/shrink OK)");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    kheap_dump_stats();
}

// ==============================================================================
// 4B. HARDWARE TIMER & REAL IRQ SELF-TEST
// ==============================================================================

static void time_smoke_test(UINT64 hhdm_offset) {
    if (!time_init(hhdm_offset, 100U)) {
        console_set_color(FB_COLOR_GRAY, FB_COLOR_BLACK);
        klog_warn("boot", "[SKIP] Hardware timer backend not yet implemented on %s", ARCH_NAME);
        console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
        return;
    }

    UINT32 timer_irq = time_get_irq();
    arch_enable_interrupts();

    // 1. Test monotonic counter delay (with timer IRQ running).
    UINT64 pre_ms = time_get_ms();
    time_delay_us(5000ULL);
    UINT64 post_delay_ms = time_get_ms();
    if ((post_delay_ms - pre_ms) < 5ULL) {
        PANIC("TIME test failed: time_delay_us(5000) advanced only %llu ms",
              (unsigned long long)(post_delay_ms - pre_ms));
    }

    UINT64 f0 = arch_irq_save();
    UINT64 t0 = time_get_ticks();
    UINT64 c0 = irq_get_count(timer_irq);
    UINT64 m0 = time_get_ms();
    arch_irq_restore(f0);

    time_sleep_ms(100ULL);

    UINT64 f1 = arch_irq_save();
    UINT64 t1 = time_get_ticks();
    UINT64 c1 = irq_get_count(timer_irq);
    UINT64 m1 = time_get_ms();
    arch_irq_restore(f1);

    UINT64 dt_ticks = t1 - t0;
    UINT64 dt_irqs  = c1 - c0;
    UINT64 dt_ms    = m1 - m0;

    if (dt_ticks == 0ULL || dt_irqs != dt_ticks || dt_ms < 100ULL) {
        PANIC("TIME test failed: ticks=%llu irqs=%llu elapsed=%llu ms",
              (unsigned long long)dt_ticks,
              (unsigned long long)dt_irqs,
              (unsigned long long)dt_ms);
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("timer", "[OK] Timer IRQ smoke test passed (ticks=%llu, irqs=%llu, elapsed=%llu ms, freq=%llu Hz)",
            (unsigned long long)dt_ticks,
            (unsigned long long)dt_irqs,
            (unsigned long long)dt_ms,
            (unsigned long long)time_get_freq_hz());
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}


// ==============================================================================
// 4C. KERNEL TASK & SCHEDULER SELF-TEST
// ==============================================================================

static volatile UINT64 g_coop_a   = 0ULL;
static volatile UINT64 g_coop_b   = 0ULL;
static volatile UINT64 g_pre_a    = 0ULL;
static volatile UINT64 g_pre_b    = 0ULL;
static volatile int    g_pre_stop = 0;

static void coop_worker(void* arg) {
    volatile UINT64* counter = (volatile UINT64*)arg;
    for (int i = 0; i < 5; i++) {
        (*counter)++;
        task_yield();
    }
    task_sleep_ms(30ULL);
    (*counter)++;
}

static void preempt_worker(void* arg) {
    volatile UINT64* counter = (volatile UINT64*)arg;
    while (!g_pre_stop) {
        (*counter)++;
        // Zero task_yield() or task_sleep_ms() calls — relies purely on timer IRQ!
    }
}

static void status_worker(void* arg) {
    if (strcmp(task_current()->name, "status") != 0) PANIC("SCHED: task name changed");
    task_exit_code((int)(UINT64)arg);
}

static void join_smoke_test(void) {
    if (task_create("oversized", status_worker, 0, ~0ULL) >= 0)
        PANIC("SCHED: oversized kernel stack accepted");
    int stale = -1;
    for (int reverse = 0; reverse < 2; reverse++) {
        char name[] = "status";
        int a = task_create(name, status_worker, (void*)19UL, 0);
        int b = task_create(name, status_worker, (void*)37UL, 0);
        name[0] = 'X';
        if (a < 0 || b < 0 || task_join(stale)) PANIC("SCHED: invalid task handle");
        task_yield(); // Let both exit before either status is consumed.
        task_reap_dead();
        int first, second;
        if (!task_join_code(reverse ? b : a, &first) ||
            !task_join_code(reverse ? a : b, &second) ||
            first != (reverse ? 37 : 19) || second != (reverse ? 19 : 37) ||
            task_join(a) || task_join(b)) PANIC("SCHED: lost or repeated exit status");
        stale = a;
    }
}

static void sched_smoke_test(void) {
    sched_init();

    // 1. Cooperative test: explicit task_yield() + non-busy task_sleep_ms().
    g_coop_a = 0ULL;
    g_coop_b = 0ULL;
    sched_set_preempt(0);

    join_smoke_test();
    int ca = task_create("coop_a", coop_worker, (void*)&g_coop_a, 0);
    int cb = task_create("coop_b", coop_worker, (void*)&g_coop_b, 0);
    if (ca < 0 || cb < 0) {
        PANIC("SCHED test failed: could not create cooperative tasks");
    }

    task_join(ca);
    task_join(cb);
    if (g_coop_a != 6ULL || g_coop_b != 6ULL) {
        PANIC("SCHED coop test failed: a=%llu b=%llu (expected 6,6)",
              (unsigned long long)g_coop_a, (unsigned long long)g_coop_b);
    }

    // 2. Preemptive test: two busy-spin tasks with NO yield must both advance.
    g_pre_a    = 0ULL;
    g_pre_b    = 0ULL;
    g_pre_stop = 0;
    sched_set_quantum(2U);
    sched_set_preempt(1);

    int pa = task_create("pre_a", preempt_worker, (void*)&g_pre_a, 0);
    int pb = task_create("pre_b", preempt_worker, (void*)&g_pre_b, 0);
    if (pa < 0 || pb < 0) {
        PANIC("SCHED test failed: could not create preemptive tasks");
    }

    UINT64 start_ms = time_get_ms();
    while ((g_pre_a == 0ULL || g_pre_b == 0ULL) && (time_get_ms() - start_ms) < 5000ULL) {
        task_sleep_ms(30ULL);
    }

    g_pre_stop = 1;
    task_join(pa);
    task_join(pb);

    if (g_pre_a == 0ULL || g_pre_b == 0ULL) {
        PANIC("SCHED preempt test failed: pre_a=%llu pre_b=%llu",
              (unsigned long long)g_pre_a, (unsigned long long)g_pre_b);
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("sched", "[OK] Scheduler smoke test passed (coop=6/6, pre_a=%llu, pre_b=%llu, switches=%llu)",
            (unsigned long long)g_pre_a,
            (unsigned long long)g_pre_b,
            (unsigned long long)sched_get_total_switches());
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

// ==============================================================================
// 4D. SYNCHRONIZATION (WAITQUEUE, MUTEX, SEMAPHORE) & PMM CONCURRENCY TEST
// ==============================================================================

static Mutex            g_test_mtx;
static volatile UINT64  g_mtx_shared   = 0ULL;
static UINT64           g_sync_hhdm    = 0ULL;

static Semaphore        g_test_sem;
static volatile UINT64  g_sem_consumed = 0ULL;

static WaitQueue        g_test_wq;
static volatile UINT32  g_wq_ready     = 0U;
static volatile int     g_wq_go        = 0;
static volatile UINT32  g_wq_woken     = 0U;

static void mtx_worker(void* arg) {
    UINT64 tag = (UINT64)(unsigned long)arg;
    for (UINT64 i = 0ULL; i < 50ULL; i++) {
        // Exercise direct PMM alloc/write/free concurrently across preempted tasks.
        UINT64 p = pmm_alloc_page_zero();
        if (p == 0ULL) {
            PANIC("SYNC test failed: pmm_alloc_page_zero returned 0");
        }
        volatile UINT64* vp = (volatile UINT64*)(g_sync_hhdm + p);
        *vp = (tag << 32) ^ i;
        if (*vp != ((tag << 32) ^ i)) {
            PANIC("SYNC test failed: PMM page readback mismatch");
        }
        pmm_free_page(p);

        // Hold mutex across a yield so contention forces TASK_BLOCKED + handoff.
        mutex_lock(&g_test_mtx);
        UINT64 val = g_mtx_shared;
        task_yield();
        g_mtx_shared = val + 1ULL;
        mutex_unlock(&g_test_mtx);
    }
}

static void sem_consumer_worker(void* arg) {
    UINT64 expected = (UINT64)(unsigned long)arg;
    for (UINT64 i = 0ULL; i < expected; i++) {
        sem_wait(&g_test_sem);
        g_sem_consumed++;
    }
}

static void wq_waiter_worker(void* arg) {
    (void)arg;
    UINT64 flags = arch_irq_save();
    g_wq_ready++;
    while (!g_wq_go) {
        wq_wait_locked(&g_test_wq);
    }
    g_wq_woken++;
    arch_irq_restore(flags);
}

static void sync_smoke_test(UINT64 hhdm_offset) {
    g_sync_hhdm = hhdm_offset;
    sched_set_quantum(1U);
    sched_set_preempt(1);

    // 1. Mutex try-lock sanity + 2-task contention + concurrent PMM leak check.
    mutex_init(&g_test_mtx);
    if (!mutex_try_lock(&g_test_mtx) || mutex_try_lock(&g_test_mtx) != 0) {
        PANIC("SYNC test failed: mutex_try_lock basic semantics broken");
    }
    mutex_unlock(&g_test_mtx);

    g_mtx_shared = 0ULL;
    UINT64 free_before = pmm_get_free_pages();

    int ma = task_create("mtx_a", mtx_worker, (void*)1UL, 0);
    int mb = task_create("mtx_b", mtx_worker, (void*)2UL, 0);
    if (ma < 0 || mb < 0) {
        PANIC("SYNC test failed: could not create mutex workers");
    }
    if (!task_join(ma) || !task_join(mb)) {
        PANIC("SYNC test failed: task_join on mutex workers failed");
    }
    if (g_mtx_shared != 100ULL) {
        PANIC("SYNC test failed: mutex lost updates (%llu != 100)",
              (unsigned long long)g_mtx_shared);
    }
    if (pmm_get_free_pages() != free_before) {
        PANIC("SYNC test failed: concurrent PMM page leak (%llu vs %llu)",
              (unsigned long long)pmm_get_free_pages(),
              (unsigned long long)free_before);
    }

    // 2. Semaphore pre-post/try_wait + blocking consumer test.
    sem_init(&g_test_sem, 0ULL);
    sem_post(&g_test_sem);
    sem_post(&g_test_sem);
    if (!sem_try_wait(&g_test_sem) || !sem_try_wait(&g_test_sem) ||
        sem_try_wait(&g_test_sem) != 0 || sem_get_count(&g_test_sem) != 0ULL) {
        PANIC("SYNC test failed: sem_post/sem_try_wait mismatch");
    }

    g_sem_consumed = 0ULL;
    int sc = task_create("sem_cons", sem_consumer_worker, (void*)5UL, 0);
    if (sc < 0) {
        PANIC("SYNC test failed: could not create semaphore consumer");
    }
    // Give the consumer time to block on count == 0 before posting permits.
    task_sleep_ms(20ULL);
    for (int i = 0; i < 5; i++) {
        sem_post(&g_test_sem);
        if (i == 2) {
            task_sleep_ms(10ULL);
        }
    }
    if (!task_join(sc) || g_sem_consumed != 5ULL || sem_get_count(&g_test_sem) != 0ULL) {
        PANIC("SYNC test failed: sem consumer mismatch (consumed=%llu, count=%llu)",
              (unsigned long long)g_sem_consumed,
              (unsigned long long)sem_get_count(&g_test_sem));
    }

    // 3. WaitQueue broadcast test: both waiters must be queued and woken together.
    wq_init(&g_test_wq);
    g_wq_ready = 0U;
    g_wq_go    = 0;
    g_wq_woken = 0U;

    int wa = task_create("wq_a", wq_waiter_worker, 0, 0);
    int wb = task_create("wq_b", wq_waiter_worker, 0, 0);
    if (wa < 0 || wb < 0) {
        PANIC("SYNC test failed: could not create WaitQueue workers");
    }
    while (1) {
        UINT64 flags = arch_irq_save();
        UINT32 ready = g_wq_ready;
        if (ready == 2U) {
            g_wq_go = 1;
            UINT32 woken = wq_wake_all_locked(&g_test_wq);
            arch_irq_restore(flags);
            if (woken != 2U) {
                PANIC("SYNC test failed: wq_wake_all woke %u tasks (expected 2)", woken);
            }
            break;
        }
        arch_irq_restore(flags);
        task_sleep_ms(10ULL);
    }
    if (!task_join(wa) || !task_join(wb) || g_wq_woken != 2U || !wq_is_empty(&g_test_wq)) {
        PANIC("SYNC test failed: WaitQueue broadcast check failed (woken=%u)", g_wq_woken);
    }

    sched_set_quantum(SCHED_DEFAULT_QUANTUM);

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("boot", "[OK] Sync smoke test passed (mutex=%llu/100, sem=%llu/5, wq=2/2, pmm_safe OK)",
            (unsigned long long)g_mtx_shared,
            (unsigned long long)g_sem_consumed);
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

// ==============================================================================
// 4E. VFS + TMPFS + DEVFS SMOKE TEST
// ==============================================================================

static void vfs_smoke_test(void) {
    vfs_init();

    VfsNode* root = tmpfs_create_root();
    if (!root || vfs_mount("/", root) != VFS_OK) {
        PANIC("VFS test failed: could not mount tmpfs on /");
    }
    if (vfs_mkdir("/dev") != VFS_OK) {
        PANIC("VFS test failed: mkdir /dev failed");
    }
    VfsNode* dev = devfs_create_root();
    if (!dev || vfs_mount("/dev", dev) != VFS_OK) {
        PANIC("VFS test failed: could not mount devfs on /dev");
    }

    // 1. Directories & error semantics.
    if (vfs_mkdir("/etc") != VFS_OK || vfs_mkdir("/etc") != VFS_ERR_EXIST) {
        PANIC("VFS test failed: mkdir /etc semantics broken");
    }
    if (vfs_mkdir("/mnt") != VFS_OK) PANIC("Cannot create /mnt");
    int home = vfs_mount_home();
    if (home > 0) klog_info("vfs", "Mounted persistent FAT32 /home");
    if (home < 0) klog_warn("vfs", "Could not mount /home (%d), continuing in RAM",home);
    if (vfs_mkdir("/tmp") != VFS_OK) {
        PANIC("VFS test failed: mkdir /tmp failed");
    }

    // 2. Multi-KiB write to force tmpfs geometric buffer growth (256 -> 8192).
    static UINT8 wbuf[5000];
    static UINT8 rbuf[5000];
    for (UINT32 i = 0U; i < sizeof(wbuf); i++) {
        wbuf[i] = (UINT8)((i * 37U + 13U) & 0xFFU);
    }

    VfsFile* f = 0;
    if (vfs_open("/etc/motd", VFS_O_RDWR | VFS_O_CREAT | VFS_O_EXCL, &f) != VFS_OK) {
        PANIC("VFS test failed: create /etc/motd failed");
    }
    if (vfs_write(f, wbuf, sizeof(wbuf)) != (long)sizeof(wbuf)) {
        PANIC("VFS test failed: write /etc/motd short write");
    }
    vfs_close(f);

    if (vfs_open("/etc/motd", VFS_O_RDONLY | VFS_O_TRUNC, &f) != VFS_ERR_ACCESS) {
        PANIC("VFS test failed: read-only truncate accepted");
    }

    // 3. Duplicate creation, access checks, path normalization, and seek.
    if (vfs_open("/etc/motd", VFS_O_RDWR | VFS_O_CREAT | VFS_O_EXCL, &f) != VFS_ERR_EXIST) {
        PANIC("VFS test failed: O_EXCL did not fail on existing file");
    }
    if (vfs_open("/etc", VFS_O_WRONLY, &f) != VFS_ERR_ISDIR) {
        PANIC("VFS test failed: opening dir for write did not return ISDIR");
    }
    if (vfs_open("/missing", VFS_O_RDONLY, &f) != VFS_ERR_NOENT) {
        PANIC("VFS test failed: missing file did not return NOENT");
    }

    VfsStat st;
    if (vfs_stat("/etc/../etc/./motd", &st) != VFS_OK ||
        st.type != VFS_NODE_FILE || st.size != sizeof(wbuf)) {
        PANIC("VFS test failed: normalized stat(/etc/motd) mismatch");
    }

    if (vfs_open("/etc//./motd", VFS_O_RDONLY, &f) != VFS_OK) {
        PANIC("VFS test failed: open normalized /etc/motd failed");
    }
    if (vfs_write(f, "x", 1ULL) != VFS_ERR_ACCESS) {
        PANIC("VFS test failed: write on O_RDONLY succeeded");
    }
    if (vfs_read(f, rbuf, sizeof(rbuf)) != (long)sizeof(rbuf)) {
        PANIC("VFS test failed: read /etc/motd short read");
    }
    for (UINT32 i = 0U; i < sizeof(wbuf); i++) {
        if (rbuf[i] != wbuf[i]) {
            PANIC("VFS test failed: readback mismatch at byte %u", i);
        }
    }
    UINT64 pos = 0ULL;
    if (vfs_seek(f, -10L, VFS_SEEK_END, &pos) != VFS_OK || pos != sizeof(wbuf) - 10ULL) {
        PANIC("VFS test failed: seek END failed");
    }
    if (vfs_read(f, rbuf, 10ULL) != 10L || rbuf[0] != wbuf[sizeof(wbuf) - 10U]) {
        PANIC("VFS test failed: seeked read mismatch");
    }
    vfs_close(f);

    // 4. Append, truncate, non-empty rmdir guard, and open-while-unlinked semantics.
    if (vfs_open("/tmp/test", VFS_O_RDWR | VFS_O_CREAT, &f) != VFS_OK) {
        PANIC("VFS test failed: create /tmp/test failed");
    }
    if (vfs_write(f, "hello", 5ULL) != 5L) {
        PANIC("VFS test failed: write /tmp/test failed");
    }
    vfs_close(f);

    if (vfs_open("/tmp/test", VFS_O_WRONLY | VFS_O_APPEND, &f) != VFS_OK) {
        PANIC("VFS test failed: open append failed");
    }
    VfsFile* other = 0;
    if (vfs_open("/tmp/test", VFS_O_WRONLY | VFS_O_APPEND, &other) != VFS_OK ||
        vfs_write(f, "!", 1ULL) != 1L || vfs_write(other, "?", 1ULL) != 1L ||
        vfs_write(f, ".", 1ULL) != 1L) {
        PANIC("VFS test failed: append write failed");
    }
    vfs_close(other);
    vfs_close(f);

    if (vfs_unlink("/tmp") != VFS_ERR_NOTEMPTY) {
        PANIC("VFS test failed: unlinking non-empty dir did not return NOTEMPTY");
    }

    if (vfs_open("/tmp/test", VFS_O_RDWR, &f) != VFS_OK) {
        PANIC("VFS test failed: reopen /tmp/test failed");
    }
    if (vfs_unlink("/tmp/test") != VFS_OK) {
        PANIC("VFS test failed: unlink open /tmp/test failed");
    }
    if (vfs_stat("/tmp/test", &st) != VFS_ERR_NOENT) {
        PANIC("VFS test failed: unlinked file still visible in namespace");
    }
    if (vfs_read(f, rbuf, 8ULL) != 8L || memcmp(rbuf, "hello!?.", 8) != 0) {
        PANIC("VFS test failed: open-while-unlinked readback mismatch");
    }
    if (vfs_truncate(f, 0ULL) != VFS_OK) {
        PANIC("VFS test failed: truncate failed");
    }
    vfs_close(f);

    if (vfs_unlink("/tmp") != VFS_OK) {
        PANIC("VFS test failed: unlink empty /tmp failed");
    }
    if (vfs_unlink("/") != VFS_ERR_BUSY || vfs_unlink("/dev") != VFS_ERR_BUSY) {
        PANIC("VFS test failed: mount point unlink protection broken");
    }

    // 5. devfs devices & mount-prefix boundary (/devices must hit tmpfs, not /dev).
    if (vfs_open("/dev/null", VFS_O_RDWR, &f) != VFS_OK ||
        vfs_write(f, "discard", 7ULL) != 7L ||
        vfs_read(f, rbuf, 4ULL) != 0L) {
        PANIC("VFS test failed: /dev/null semantics broken");
    }
    vfs_close(f);

    rbuf[0] = 0xAAU; rbuf[1] = 0x55U;
    if (vfs_open("/dev/zero", VFS_O_RDONLY, &f) != VFS_OK ||
        vfs_read(f, rbuf, 2ULL) != 2L || rbuf[0] != 0U || rbuf[1] != 0U) {
        PANIC("VFS test failed: /dev/zero semantics broken");
    }
    vfs_close(f);

    if (vfs_stat("/dev/console", &st) != VFS_OK || st.type != VFS_NODE_DEV) {
        PANIC("VFS test failed: /dev/console missing");
    }
    if (vfs_open("/devices", VFS_O_RDWR | VFS_O_CREAT, &f) != VFS_OK) {
        PANIC("VFS test failed: mount boundary check failed on /devices");
    }
    vfs_close(f);
    vfs_unlink("/devices");

    // 6. Diagnostic snapshots must reject writes and release their storage.
    UINT64 before_snapshot = kheap_get_used_bytes();
    if (vfs_open("/dev/kmsg", VFS_O_WRONLY | VFS_O_TRUNC, &f) != VFS_ERR_ACCESS ||
        vfs_open("/dev/kmsg", VFS_O_RDONLY, &f) != VFS_OK)
        PANIC("VFS test failed: /dev/kmsg access");
    char header[8];
    if (vfs_read(f, header, 1) != 1 || header[0] != '[' ||
        vfs_read(f, header, 1) != 1 || header[0] == '[')
        PANIC("VFS test failed: /dev/kmsg offset");
    vfs_close(f);
    if (vfs_open("/dev/devices", VFS_O_RDONLY, &f) != VFS_OK ||
        vfs_read(f, header, 8) != 8 || memcmp(header, "Devices:", 8))
        PANIC("VFS test failed: /dev/devices");
    vfs_close(f);
    if (kheap_get_used_bytes() != before_snapshot)
        PANIC("VFS test failed: diagnostic snapshot leak");

    // 7. Exercise byte offsets and a partial-sector write only in RAM.
    if (vfs_open("/dev/ram0", VFS_O_RDWR, &f) ||
        vfs_seek(f, 510, VFS_SEEK_SET, 0) || vfs_write(f, "test", 4) != 4 ||
        vfs_seek(f, -5, VFS_SEEK_CUR, 0) || vfs_read(f, header, 6) != 6 ||
        memcmp(header, "\0test\0", 6) || vfs_seek(f, 510, VFS_SEEK_SET, 0) ||
        vfs_write(f, "\0\0\0\0", 4) != 4 || vfs_seek(f, 0, VFS_SEEK_END, 0) ||
        vfs_read(f, header, 1) != 0 || vfs_write(f, "x", 1) != VFS_ERR_FBIG ||
        vfs_seek(f, 1, VFS_SEEK_END, 0) != VFS_ERR_INVAL)
        PANIC("VFS test failed: RAM disk offsets");
    vfs_close(f);
    klog_info("block", "Seekable devfs smoke test passed");

    // 8. Directory enumeration includes snapshots, disks and partitions.
    if (vfs_open("/dev", VFS_O_RDONLY, &f) != VFS_OK) {
        PANIC("VFS test failed: open /dev dir failed");
    }
    VfsDirent ent;
    UINT32 dev_entries = 0U;
    while (vfs_readdir(f, &ent) > 0) {
        dev_entries++;
    }
    if (vfs_seek(f, 0, VFS_SEEK_SET, &pos) || pos ||
        vfs_readdir(f, &ent) != 1 || strcmp(ent.name, "null") ||
        vfs_seek(f, 2, VFS_SEEK_SET, &pos) || pos != 2 ||
        vfs_seek(f, dev_entries + 1, VFS_SEEK_SET, 0) != VFS_ERR_INVAL ||
        vfs_seek(f, 0, VFS_SEEK_CUR, &pos) || pos != 2 ||
        vfs_readdir(f, &ent) != 1 || strcmp(ent.name, "console") ||
        vfs_seek(f, dev_entries, VFS_SEEK_SET, 0) || vfs_readdir(f, &ent) != 0) {
        PANIC("VFS test failed: directory seek");
    }
    vfs_close(f);
    if (dev_entries != 6U + block_node_count()) {
        PANIC("VFS test failed: unexpected /dev entry count %u", dev_entries);
    }

    if (!kheap_validate()) {
        PANIC("VFS test failed: kheap corruption detected");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("vfs", "[OK] VFS smoke test passed (tmpfs + devfs + refcount/unlink OK)");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

// ==============================================================================
// 4F. SYSCALL DISPATCHER & PER-TASK FD TABLE SMOKE TEST
// ==============================================================================

static void cwd_test_child(void* arg) {
    if (syscall_dispatch_kernel(SYS_GETPPID, 0, 0, 0, 0, 0, 0) != (long)arg)
        PANIC("CWD test: parent ID mismatch");
    char cwd[SYS_PATH_MAX];
    if (syscall_dispatch_kernel(SYS_GETCWD, (UINT64)cwd, sizeof(cwd), 0, 0, 0, 0) != 9 ||
        strcmp(cwd, "/cwd-test") ||
        syscall_dispatch_kernel(SYS_CHDIR, (UINT64)"../dev", 0, 0, 0, 0, 0) != SYS_OK ||
        vfs_unlink("/cwd-test") != VFS_ERR_BUSY) {
        PANIC("CWD test: inheritance or active directory protection failed");
    }
    long fd = syscall_dispatch_kernel(SYS_OPEN, (UINT64)"./null", SYS_O_RDONLY, 0, 0, 0, 0);
    if (fd < 0 || syscall_dispatch_kernel(SYS_CLOSE, (UINT64)fd, 0, 0, 0, 0, 0) != SYS_OK)
        PANIC("CWD test: relative devfs open failed");
}

static void cwd_smoke_test(void) {
    char cwd[SYS_PATH_MAX];
    cwd[0] = '!';
    if (syscall_dispatch_kernel(SYS_GETCWD, (UINT64)cwd, 1, 0, 0, 0, 0) != SYS_ERR_NAMETOOLONG ||
        cwd[0] != '!' ||
        syscall_dispatch_from_user(SYS_GETCWD, 0, sizeof(cwd), 0, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_kernel(SYS_MKDIR, (UINT64)"cwd-test", 0, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_CHDIR, (UINT64)"./cwd-test//.", 0, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_CHDIR, (UINT64)"/dev/null", 0, 0, 0, 0, 0) != SYS_ERR_NOTDIR ||
        syscall_dispatch_kernel(SYS_CHDIR, (UINT64)"missing/..", 0, 0, 0, 0, 0) != SYS_ERR_NOENT)
        PANIC("CWD test: bounds, creation or directory validation failed");

    int child = task_create("cwd_test", cwd_test_child, (void*)(UINT64)task_current()->id, 0);
    if (!task_join(child) ||
        syscall_dispatch_kernel(SYS_GETCWD, (UINT64)cwd, 10, 0, 0, 0, 0) != 9 ||
        strcmp(cwd, "/cwd-test") ||
        syscall_dispatch_kernel(SYS_CHDIR, (UINT64)"../..", 0, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_UNLINK, (UINT64)"cwd-test", 0, 0, 0, 0, 0) != SYS_OK)
        PANIC("CWD test: isolation or cleanup failed");
    klog_info("boot", "[OK] CWD smoke test passed");
}

// Exercise a real shared open file description, including replacement and
// independent descriptor flags. Leave the file size as the caller found it.
static void descriptor_smoke_test(UINT64 fd, UINT64 size) {
    long other = syscall_dispatch_kernel(SYS_OPEN, (UINT64)"/dev/null", SYS_O_RDONLY, 0, 0, 0, 0);
    if (other < 0 ||
        syscall_dispatch_kernel(SYS_FTRUNCATE, (UINT64)other, 2, 0, 0, 0, 0) != SYS_ERR_BADF ||
        syscall_dispatch_kernel(SYS_FCNTL, fd, SYS_F_SETFD, SYS_FD_CLOEXEC, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_DUP2, fd, fd, 0, 0, 0, 0) != (long)fd ||
        syscall_dispatch_kernel(SYS_DUP2, fd, (UINT64)other, 0, 0, 0, 0) != other ||
        syscall_dispatch_kernel(SYS_FCNTL, (UINT64)other, SYS_F_GETFD, 0, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_FCNTL, fd, SYS_F_GETFD, 0, 0, 0, 0) != SYS_FD_CLOEXEC)
        PANIC("SYSCALL test: descriptor flags or replacement failed");

    long copy = syscall_dispatch_kernel(SYS_FCNTL, fd, SYS_F_DUPFD, 7, 0, 0, 0);
    if (copy != 7 ||
        syscall_dispatch_kernel(SYS_FCNTL, (UINT64)copy, SYS_F_SETFL, SYS_O_APPEND, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_FCNTL, fd, SYS_F_GETFL, 0, 0, 0, 0) != (SYS_O_RDWR | SYS_O_APPEND) ||
        syscall_dispatch_kernel(SYS_SEEK, (UINT64)copy, 10, SYS_SEEK_SET, 0, 0, 0) != 10 ||
        syscall_dispatch_kernel(SYS_CLOSE, (UINT64)copy, 0, 0, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_FTRUNCATE, (UINT64)other, 4, 0, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_CLOSE, (UINT64)other, 0, 0, 0, 0, 0) != 0 ||
        syscall_dispatch_kernel(SYS_SEEK, fd, 0, SYS_SEEK_CUR, 0, 0, 0) != 10 ||
        syscall_dispatch_kernel(SYS_SEEK, fd, 0, SYS_SEEK_END, 0, 0, 0) != 4 ||
        syscall_dispatch_kernel(SYS_FTRUNCATE, fd, size, 0, 0, 0, 0) != 0)
        PANIC("SYSCALL test: shared offset, status flags or truncate failed");

    UINT8 byte = 1;
    if (syscall_dispatch_kernel(SYS_READ, fd, (UINT64)&byte, 1, 0, 0, 0) != 1 || byte)
        PANIC("SYSCALL test: extended bytes must be zero");
    klog_info("boot", "[OK] Descriptor smoke test passed");
}

static void syscall_test_worker(void* arg) {
    (void)arg;
    Task* self = task_current();

    if (task_fd_init_stdio(self) != VFS_OK) {
        PANIC("SYSCALL test failed: task_fd_init_stdio failed");
    }

    cwd_smoke_test();

    // Verify stdio access directions (fd 0 = RO, fd 1/2 = WO).
    UINT8 dummy = 0U;
    if (syscall_dispatch_kernel(SYS_WRITE, SYS_FD_STDIN,
                                (UINT64)(unsigned long)"x", 1ULL, 0, 0, 0) != SYS_ERR_ACCESS) {
        PANIC("SYSCALL test failed: write to stdin did not return ACCESS");
    }
    if (syscall_dispatch_kernel(SYS_READ, SYS_FD_STDOUT,
                                (UINT64)(unsigned long)&dummy, 1ULL, 0, 0, 0) != SYS_ERR_ACCESS) {
        PANIC("SYSCALL test failed: read from stdout did not return ACCESS");
    }

    const char banner[] = "[SYS] stdout via fd 1 OK\n";
    if (syscall_dispatch_kernel(SYS_WRITE, SYS_FD_STDOUT,
                                (UINT64)(unsigned long)banner,
                                (UINT64)(sizeof(banner) - 1U), 0, 0, 0)
        != (long)(sizeof(banner) - 1U)) {
        PANIC("SYSCALL test failed: stdout write failed");
    }

    // Basic metadata & scheduler syscalls.
    long pid = syscall_dispatch_kernel(SYS_GETPID, 0, 0, 0, 0, 0, 0);
    if (pid != (long)self->id) {
        PANIC("SYSCALL test failed: SYS_GETPID mismatch");
    }
    long t0 = syscall_dispatch_kernel(SYS_UPTIME_MS, 0, 0, 0, 0, 0, 0);
    syscall_dispatch_kernel(SYS_SLEEP_MS, 20ULL, 0, 0, 0, 0, 0);
    long t1 = syscall_dispatch_kernel(SYS_UPTIME_MS, 0, 0, 0, 0, 0, 0);
    if (t1 < t0) {
        PANIC("SYSCALL test failed: uptime went backwards");
    }
    syscall_dispatch_kernel(SYS_YIELD, 0, 0, 0, 0, 0, 0);

    // File lifecycle (> 256 bytes to exercise chunked bounce copies).
    if (syscall_dispatch_kernel(SYS_MKDIR,
                                (UINT64)(unsigned long)"/systest", 0, 0, 0, 0, 0) != SYS_OK) {
        PANIC("SYSCALL test failed: SYS_MKDIR failed");
    }

    long fd = syscall_dispatch_kernel(SYS_OPEN,
                                      (UINT64)(unsigned long)"/systest/hello.txt",
                                      SYS_O_RDWR | SYS_O_CREAT | SYS_O_EXCL, 0, 0, 0, 0);
    if (fd != 3L) {
        PANIC("SYSCALL test failed: expected fd=3, got %ld", fd);
    }

    static UINT8 wbuf[600];
    static UINT8 rbuf[600];
    for (UINT32 i = 0U; i < sizeof(wbuf); i++) {
        wbuf[i] = (UINT8)((i * 19U + 7U) & 0xFFU);
    }

    if (syscall_dispatch_kernel(SYS_WRITE, (UINT64)fd,
                                (UINT64)(unsigned long)wbuf, sizeof(wbuf), 0, 0, 0)
        != (long)sizeof(wbuf)) {
        PANIC("SYSCALL test failed: SYS_WRITE short write");
    }
    if (syscall_dispatch_kernel(SYS_SEEK, (UINT64)fd, 0ULL, SYS_SEEK_SET, 0, 0, 0) != 0L) {
        PANIC("SYSCALL test failed: SYS_SEEK failed");
    }
    if (syscall_dispatch_from_user(SYS_READ, (UINT64)fd, 0, 1, 0, 0, 0) != SYS_ERR_FAULT) {
        PANIC("SYSCALL test failed: bad read destination accepted");
    }
    if (syscall_dispatch_kernel(SYS_READ, (UINT64)fd,
                                (UINT64)(unsigned long)rbuf, sizeof(rbuf), 0, 0, 0)
        != (long)sizeof(rbuf)) {
        PANIC("SYSCALL test failed: SYS_READ short read");
    }
    for (UINT32 i = 0U; i < sizeof(wbuf); i++) {
        if (rbuf[i] != wbuf[i]) {
            PANIC("SYSCALL test failed: readback mismatch at %u", i);
        }
    }

    SysStat st1, st2;
    if (syscall_dispatch_kernel(SYS_STAT, (UINT64)(unsigned long)"/systest/hello.txt",
                                (UINT64)(unsigned long)&st1, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_FSTAT, (UINT64)fd,
                                (UINT64)(unsigned long)&st2, 0, 0, 0, 0) != SYS_OK ||
        st1.size != sizeof(wbuf) || st2.ino != st1.ino) {
        PANIC("SYSCALL test failed: SYS_STAT / SYS_FSTAT mismatch");
    }
    descriptor_smoke_test((UINT64)fd, sizeof(wbuf));

    if (syscall_dispatch_kernel(SYS_CLOSE, (UINT64)fd, 0, 0, 0, 0, 0) != SYS_OK) {
        PANIC("SYSCALL test failed: SYS_CLOSE failed");
    }
    if (syscall_dispatch_kernel(SYS_READ, 99ULL,
                                (UINT64)(unsigned long)rbuf, 1ULL, 0, 0, 0) != SYS_ERR_BADF) {
        PANIC("SYSCALL test failed: bad fd did not return BADF");
    }

    // Readdir check on /systest.
    long dfd = syscall_dispatch_kernel(SYS_OPEN, (UINT64)(unsigned long)"/systest",
                                       SYS_O_RDONLY, 0, 0, 0, 0);
    SysDirent ent;
    if (dfd < 0L ||
        syscall_dispatch_from_user(SYS_READDIR, (UINT64)dfd, ~0ULL, 0, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_kernel(SYS_READDIR, (UINT64)dfd,
                                (UINT64)(unsigned long)&ent, 0, 0, 0, 0) != 1L ||
        syscall_dispatch_kernel(SYS_READDIR, (UINT64)dfd,
                                (UINT64)(unsigned long)&ent, 0, 0, 0, 0) != 0L) {
        PANIC("SYSCALL test failed: SYS_READDIR mismatch");
    }
    syscall_dispatch_kernel(SYS_CLOSE, (UINT64)dfd, 0, 0, 0, 0, 0);

    // Verify FD table limit (SYS_ERR_MFILE) with zero leaked handles.
    int extra_fds[TASK_MAX_FDS];
    UINT32 opened = 0U;
    while (opened < TASK_MAX_FDS) {
        long efd = syscall_dispatch_kernel(SYS_OPEN, (UINT64)(unsigned long)"/dev/null",
                                           SYS_O_RDWR, 0, 0, 0, 0);
        if (efd == SYS_ERR_MFILE) break;
        if (efd < 0L) PANIC("SYSCALL test failed: unexpected open error %ld", efd);
        extra_fds[opened++] = (int)efd;
    }
    if (opened != (TASK_MAX_FDS - 3U)) {
        PANIC("SYSCALL test failed: expected %u extra fds, got %u",
              TASK_MAX_FDS - 3U, opened);
    }
    // A pipe needs two free descriptors. On failure it must leave the
    // last slot available and the caller's descriptor pair untouched.
    int pair[2] = { -1, -1 };
    int last = extra_fds[--opened];
    if (syscall_dispatch_kernel(SYS_CLOSE, last, 0, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_PIPE, (UINT64)pair, 0, 0, 0, 0, 0) != SYS_ERR_MFILE ||
        pair[0] != -1 || pair[1] != -1 ||
        syscall_dispatch_kernel(SYS_OPEN, (UINT64)"/dev/null", SYS_O_RDONLY, 0, 0, 0, 0) != last) {
        PANIC("SYSCALL test failed: pipe with one free descriptor");
    }
    extra_fds[opened++] = last;
    VfsStat unchanged;
    if (syscall_dispatch_kernel(SYS_OPEN, (UINT64)"/systest/hello.txt",
                                SYS_O_WRONLY | SYS_O_TRUNC, 0, 0, 0, 0) != SYS_ERR_MFILE ||
        vfs_stat("/systest/hello.txt", &unchanged) != VFS_OK || unchanged.size != sizeof(wbuf) ||
        syscall_dispatch_kernel(SYS_OPEN, (UINT64)"/systest/new",
                                SYS_O_WRONLY | SYS_O_CREAT, 0, 0, 0, 0) != SYS_ERR_MFILE ||
        vfs_stat("/systest/new", &unchanged) != VFS_ERR_NOENT) {
        PANIC("SYSCALL test failed: failed open changed filesystem");
    }
    for (UINT32 i = 0U; i < opened; i++) {
        syscall_dispatch_kernel(SYS_CLOSE, (UINT64)extra_fds[i], 0, 0, 0, 0, 0);
    }

    if (syscall_dispatch_kernel(SYS_UNLINK, (UINT64)(unsigned long)"/systest/hello.txt",
                                0, 0, 0, 0, 0) != SYS_OK ||
        syscall_dispatch_kernel(SYS_UNLINK, (UINT64)(unsigned long)"/systest",
                                0, 0, 0, 0, 0) != SYS_OK) {
        PANIC("SYSCALL test failed: SYS_UNLINK cleanup failed");
    }

    // User-pointer validation checks (must reject NULL, kernel stack, overflow).
    if (syscall_dispatch_from_user(SYS_PIPE, 0, 0, 0, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_from_user(SYS_WRITE, SYS_FD_STDOUT, 0ULL, 1ULL, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_from_user(SYS_WRITE, SYS_FD_STDOUT,
                                   (UINT64)(unsigned long)&dummy, 1ULL, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_from_user(SYS_WRITE, SYS_FD_STDOUT,
                                   0xFFFFFFFFFFFFFFF0ULL, 32ULL, 0, 0, 0) != SYS_ERR_FAULT ||
        syscall_dispatch_from_user(999ULL, 0, 0, 0, 0, 0, 0) != SYS_ERR_NOSYS) {
        PANIC("SYSCALL test failed: user pointer / NOSYS guard broken");
    }

    // Exit with non-zero code; task_exit_code() must also auto-close stdio fds 0..2.
    syscall_dispatch_kernel(SYS_EXIT, 42ULL, 0, 0, 0, 0, 0);
}

static void syscall_smoke_test(UINT64 hhdm_offset) {
    syscall_init(hhdm_offset);

    int tid = task_create("sys_test", syscall_test_worker, 0, 0ULL);
    if (tid < 0) {
        PANIC("SYSCALL test failed: task_create failed");
    }

    int exit_code = -1;
    if (!task_join_code(tid, &exit_code) || exit_code != 42) {
        PANIC("SYSCALL test failed: expected exit_code=42, got %d", exit_code);
    }

    if (!kheap_validate()) {
        PANIC("SYSCALL test failed: kheap corruption detected");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("syscall", "[OK] Syscall smoke test passed (fds/stdio/IO/MFILE/fault-guard, exit=%d OK)",
            exit_code);
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

// ==============================================================================
// 4G. REAL USER MODE (RING 3 / EL0 / U-MODE) ISOLATION SMOKE TEST
// ==============================================================================

#define UTEST_CODE_VA      0x0000000000400000ULL
#define UTEST_RODATA_VA    0x0000000000401000ULL
#define UTEST_STACK_PAGES  4ULL
#define UTEST_STACK_TOP    0x0000000000800000ULL

static const char g_user_msg[] = "[USER] Hello from user mode!\n"; // 29 bytes

#if defined(__x86_64__)
static const UINT8 g_u_hello[] = {
    0xB8, 0x01, 0x00, 0x00, 0x00, // mov eax, 1 (SYS_WRITE)
    0xBF, 0x01, 0x00, 0x00, 0x00, // mov edi, 1 (SYS_FD_STDOUT)
    0xBE, 0x00, 0x10, 0x40, 0x00, // mov esi, 0x00401000
    0xBA, 0x1D, 0x00, 0x00, 0x00, // mov edx, 29
    0xCD, 0x80,                   // int 0x80
    0x31, 0xC0,                   // xor eax, eax (SYS_EXIT)
    0xBF, 0x4D, 0x00, 0x00, 0x00, // mov edi, 77
    0xCD, 0x80,                   // int 0x80
    0xEB, 0xFE                    // jmp .
};

static const UINT8 g_u_roguard[] = {
    0xB8, 0x06, 0x00, 0x00, 0x00, // mov eax, 6 (SYS_STAT)
    0xBF, 0x20, 0x10, 0x40, 0x00, // mov edi, 0x00401020 ("/")
    0xBE, 0x20, 0x10, 0x40, 0x00, // mov esi, 0x00401020 (RO page -> EFAULT)
    0xCD, 0x80,                   // int 0x80
    0x48, 0x89, 0xC7,             // mov rdi, rax
    0x31, 0xC0,                   // xor eax, eax (SYS_EXIT)
    0xCD, 0x80,                   // int 0x80
    0xEB, 0xFE                    // jmp .
};

static const UINT8 g_u_fault[] = {
    0x48, 0xC7, 0xC0, 0x00, 0x00, 0x00, 0x80, // mov rax, 0xFFFFFFFF80000000
    0x48, 0x8B, 0x00,                         // mov rax, [rax]
    0xEB, 0xFE                                // jmp .
};

#elif defined(__aarch64__)
static const UINT32 g_u_hello[] = {
    0xD2800028U, // mov  x8, #1 (SYS_WRITE)
    0xD2800020U, // mov  x0, #1 (SYS_FD_STDOUT)
    0xD2820001U, // movz x1, #0x1000
    0xF2A00801U, // movk x1, #0x0040, lsl #16 (0x00401000)
    0xD28003A2U, // mov  x2, #29
    0xD4000001U, // svc  #0
    0xD2800008U, // mov  x8, #0 (SYS_EXIT)
    0xD28009A0U, // mov  x0, #77
    0xD4000001U, // svc  #0
    0x14000000U  // b    .
};

static const UINT32 g_u_roguard[] = {
    0xD28000C8U, // mov  x8, #6 (SYS_STAT)
    0xD2820400U, // movz x0, #0x1020
    0xF2A00800U, // movk x0, #0x0040, lsl #16 (0x00401020)
    0xAA0003E1U, // mov  x1, x0
    0xD4000001U, // svc  #0
    0xD2800008U, // mov  x8, #0 (SYS_EXIT)
    0xD4000001U, // svc  #0
    0x14000000U  // b    .
};

static const UINT32 g_u_fault[] = {
    0xD2B00000U, // movz x0, #0x8000, lsl #16
    0xF2DFFFE0U, // movk x0, #0xFFFF, lsl #32
    0xF2FFFFE0U, // movk x0, #0xFFFF, lsl #48 (0xFFFFFFFF80000000)
    0xF9400000U, // ldr  x0, [x0]
    0x14000000U  // b    .
};

#elif defined(__riscv) || defined(__riscv__)
static const UINT32 g_u_hello[] = {
    0x00100893U, // addi a7, x0, 1  (SYS_WRITE)
    0x00100513U, // addi a0, x0, 1  (SYS_FD_STDOUT)
    0x004015B7U, // lui  a1, 0x401  (0x00401000)
    0x01D00613U, // addi a2, x0, 29
    0x00000073U, // ecall
    0x00000893U, // addi a7, x0, 0  (SYS_EXIT)
    0x04D00513U, // addi a0, x0, 77
    0x00000073U, // ecall
    0x0000006FU  // j    .
};

static const UINT32 g_u_roguard[] = {
    0x00600893U, // addi a7, x0, 6  (SYS_STAT)
    0x00401537U, // lui  a0, 0x401
    0x02050513U, // addi a0, a0, 0x20 (0x00401020)
    0x00050593U, // addi a1, a0, 0
    0x00000073U, // ecall
    0x00000893U, // addi a7, x0, 0  (SYS_EXIT)
    0x00000073U, // ecall
    0x0000006FU  // j    .
};

static const UINT32 g_u_fault[] = {
    0x80000537U, // lui  a0, 0x80000 (0xFFFFFFFF80000000)
    0x00053503U, // ld   a0, 0(a0)
    0x0000006FU  // j    .
};
#endif

static int run_user_blob(const char* name, UINT64 hhdm_offset,
                         const void* code, UINT64 code_len) {
    UINT64 as = vmm_arch_user_create();
    if (as == 0ULL) PANIC("USER test '%s': vmm_arch_user_create failed", name);

    // 1. Code page (RX, user-only).
    UINT64 code_phys = pmm_alloc_page_zero();
    if (code_phys == 0ULL) PANIC("USER test '%s': OOM code page", name);
    memcpy((void*)(hhdm_offset + code_phys), code, (size_t)code_len);
    if (!vmm_arch_user_map_4kb(as, UTEST_CODE_VA, code_phys,
                               VMM_FLAG_USER | VMM_FLAG_EXEC)) {
        PANIC("USER test '%s': map code failed", name);
    }

    // 2. Read-only data page (RO, non-exec): message at +0x00, "/" at +0x20.
    UINT64 ro_phys = pmm_alloc_page_zero();
    if (ro_phys == 0ULL) PANIC("USER test '%s': OOM rodata page", name);
    UINT8* ro_ptr = (UINT8*)(hhdm_offset + ro_phys);
    memcpy(ro_ptr, g_user_msg, sizeof(g_user_msg) - 1U);
    ro_ptr[0x20] = '/';
    ro_ptr[0x21] = '\0';
    if (!vmm_arch_user_map_4kb(as, UTEST_RODATA_VA, ro_phys, VMM_FLAG_USER)) {
        PANIC("USER test '%s': map rodata failed", name);
    }

    // 3. Guarded user stack (RW, non-exec, unmapped guard below).
    for (UINT64 i = 0ULL; i < UTEST_STACK_PAGES; i++) {
        UINT64 sp_phys = pmm_alloc_page_zero();
        if (sp_phys == 0ULL) PANIC("USER test '%s': OOM stack page", name);
        UINT64 va = UTEST_STACK_TOP - ((i + 1ULL) * PAGE_SIZE);
        if (!vmm_arch_user_map_4kb(as, va, sp_phys,
                                   VMM_FLAG_USER | VMM_FLAG_WRITE)) {
            PANIC("USER test '%s': map stack failed", name);
        }
    }

    int tid = task_create_user(name, as, UTEST_CODE_VA, UTEST_STACK_TOP, 0ULL, 0, ABI_JOS);
    if (tid < 0) {
        vmm_arch_user_destroy(as);
        PANIC("USER test '%s': task_create_user failed", name);
    }

    int exit_code = 0;
    if (!task_join_code(tid, &exit_code)) {
        PANIC("USER test '%s': task_join_code failed", name);
    }
    return exit_code;
}

static void user_mode_smoke_test(UINT64 hhdm_offset) {
    int rc_hello = run_user_blob("u_hello", hhdm_offset, g_u_hello, sizeof(g_u_hello));
    if (rc_hello != 77) {
        PANIC("USER test failed: u_hello exited with %d (expected 77)", rc_hello);
    }

    int rc_ro = run_user_blob("u_roguard", hhdm_offset, g_u_roguard, sizeof(g_u_roguard));
    if (rc_ro != SYS_ERR_FAULT) {
        PANIC("USER test failed: u_roguard exited with %d (expected %d)",
              rc_ro, SYS_ERR_FAULT);
    }

    int rc_fault = run_user_blob("u_fault", hhdm_offset, g_u_fault, sizeof(g_u_fault));
    if (rc_fault != -1) {
        PANIC("USER test failed: u_fault exited with %d (expected -1)", rc_fault);
    }

    if (!kheap_validate()) {
        PANIC("USER test failed: kheap corruption detected");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("boot", "[OK] User-mode smoke test passed (hello=%d, roguard=%d, fault=%d OK)",
            rc_hello, rc_ro, rc_fault);
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
}

// ==============================================================================
// 4H. ELF64 LOADER & /bin/hello END-TO-END SMOKE TEST
// ==============================================================================

// Each table emitted by embedded_user.S has one range per CpuFp value.
typedef struct { const UINT8* start; const UINT8* end; } UserImage;
extern const UINT8 g_user_fp_max;
extern const UserImage g_hello_images[], g_echo_images[], g_ls_images[], g_cat_images[];
extern const UserImage g_sleep_images[], g_sh_images[], g_abi_probe_images[];
extern const UINT8 g_pe_probe_start[], g_pe_probe_end[];

static int install_user_bin(const char* path, const UINT8* start, const UINT8* end) {
    if ((UINT64)end <= (UINT64)start) return VFS_ERR_INVAL;
    UINT64 size = (UINT64)end - (UINT64)start;
    VfsFile* f = 0;
    int rc = vfs_open(path, VFS_O_WRONLY | VFS_O_CREAT | VFS_O_EXCL, &f);
    if (rc != VFS_OK) return rc;
    long n = vfs_write(f, start, size);
    vfs_close(f);
    if (n == (long)size) return VFS_OK;
    vfs_unlink(path);
    return n < 0 ? (int)n : VFS_ERR_INVAL;
}

static int install_user_bins(void) {
    static const struct {
        const char* path;
        const UserImage* images;
    } bins[] = {
        { "/bin/hello", g_hello_images },
        { "/bin/echo", g_echo_images },
        { "/bin/ls", g_ls_images },
        { "/bin/cat", g_cat_images },
        { "/bin/sleep", g_sleep_images },
        { "/bin/abi-probe", g_abi_probe_images },
        { "/bin/sh", g_sh_images },
    };
    cpu_caps.user_fp = cpu_select_fp(cpu_caps.fp, (CpuFp)g_user_fp_max);
    klog_info("cpu", "%s, fp32=%u fp64=%u, user FP=%s", cpu_caps.arch,
              (unsigned)cpu_caps.fp32, (unsigned)cpu_caps.fp64, cpu_profile(cpu_caps.user_fp));
    int rc = vfs_mkdir("/bin");
    if (rc != VFS_OK && rc != VFS_ERR_EXIST) {
        klog_error("boot", "[ERR] Cannot create /bin (%d)", rc);
        return 0;
    }
    for (UINT32 i = 0; i < sizeof(bins) / sizeof(bins[0]); i++) {
        UserImage image = bins[i].images[cpu_caps.user_fp];
        rc = install_user_bin(bins[i].path, image.start, image.end);
        if (rc != VFS_OK) {
            klog_error("boot", "[ERR] Cannot install %s (%d)", bins[i].path, rc);
            return 0;
        }
    }
    rc = install_user_bin("/bin/probe.exe", g_pe_probe_start, g_pe_probe_end);
    if (rc != VFS_OK) klog_error("boot", "[ERR] Cannot install /bin/probe.exe (%d)", rc);
    return rc == VFS_OK;
}

static int elf64_smoke_test(void) {
    UserImage hello = g_hello_images[cpu_caps.user_fp];
    UINT64 elf_size = (UINT64)hello.end - (UINT64)hello.start;
    // Negative parser guard tests (must fail cleanly without leaking pages).
    ExecImage bad_res;
    UINT8 bad_buf[128];
    if (elf_size < sizeof(bad_buf)) return 0;
    memset(bad_buf, 0, sizeof(bad_buf));
    if (elf64_load_memory(bad_buf, sizeof(bad_buf), &bad_res) != EXEC_ERR_FORMAT) {
        PANIC("ELF64 test failed: zeroed header was not rejected");
    }

    memcpy(bad_buf, hello.start, sizeof(bad_buf));
#if defined(__riscv)
    // Reject a quad ABI before processing any program headers.
    bad_buf[48] |= 6U;
    if (elf64_load_memory(bad_buf, sizeof(bad_buf), &bad_res) != EXEC_ERR_ABI) {
        PANIC("ELF64 test failed: unsupported floating-point ABI accepted");
    }
    bad_buf[48] = hello.start[48];
#endif
    bad_buf[18] = 0xFFU; // Corrupt e_machine low byte
    bad_buf[19] = 0x00U;
    if (elf64_load_memory(bad_buf, sizeof(bad_buf), &bad_res) != EXEC_ERR_ARCH) {
        PANIC("ELF64 test failed: wrong e_machine was not rejected");
    }

    // Load and execute /bin/hello directly from VFS.
    int tid = -1;
    int rc  = exec_spawn("/bin/hello", "hello", &tid);
    if (rc != EXEC_OK || tid < 0) {
        klog_error("boot", "[ERR] Cannot start hello (%s)", exec_strerror(rc));
        return 0;
    }

    int exit_code = -1;
    if (!task_join_code(tid, &exit_code) || exit_code != 100) {
        klog_error("boot", "[ERR] hello exited with %d (expected 100)", exit_code);
        return 0;
    }

    if (!kheap_validate()) {
        PANIC("ELF64 test failed: kheap corruption detected");
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("exec", "[OK] ELF64 smoke test passed (/bin/hello, %llu bytes, exit=%d OK)",
            (unsigned long long)elf_size, exit_code);
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    return 1;
}

// The boot task owns the console session. Never start a second reader while
// the user shell is alive. A user fault exits with status -1 on all targets.
static void run_user_shell(void) {
    int tid = -1;
    int rc = exec_spawn("/bin/sh", "sh", &tid);
    if (rc != EXEC_OK) {
        klog_error("shell", "[ERR] Cannot start /bin/sh (%s)", exec_strerror(rc));
        return;
    }
    int status;
    if (!task_join_code(tid, &status)) {
        klog_error("shell", "[ERR] Lost shell task %d", tid);
        return;
    }
    klog_info("shell", "/bin/sh exited (status %d)", status);
}

// ==============================================================================
// 5. PHASE 2 ENTRY — GUARDED STACK, STRICT VMM, IRQ & KERNEL HEAP
// ==============================================================================

// Invoked via arch_switch_stack_and_call() after vmm_init() has activated the
// kernel's permanent page tables. Runs VMM, string, IRQ, KHeap, timer, and
// scheduler smoke tests.
static void kernel_main(void* arg) {
    BootInfo* bi = (BootInfo*)arg;

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("vmm", "[OK] VMM initialized & switched to guarded kernel stack");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    vmm_dump_info();

    // 1. Verify the bootloader identity map is gone (NULL unmapped), the stack
    //    guard page remains unmapped, and active kernel regions are mapped.
    if (vmm_virt_to_phys(0ULL) != 0ULL) {
        PANIC("VMM test failed: address 0x0 is still mapped!");
    }
    if (vmm_virt_to_phys(VMM_KSTACK_GUARD) != 0ULL) {
        PANIC("VMM test failed: kernel stack guard page is mapped!");
    }
    if (vmm_virt_to_phys((UINT64)(unsigned long)_rodata_start) == 0ULL) {
        PANIC("VMM test failed: .rodata is not mapped!");
    }
    if (vmm_virt_to_phys(vmm_get_kernel_stack_top() - PAGE_SIZE) == 0ULL) {
        PANIC("VMM test failed: kernel stack top page is not mapped!");
    }

    // 2. Verify higher-half .text translates back to the bootloader-reported
    //    physical load address (guaranteed because .text.prologue sits first).
    UINT64 text_phys = vmm_virt_to_phys((UINT64)(unsigned long)_text_start);
    if (text_phys != bi->KernelPhysicalBase) {
        PANIC("VMM test failed: .text phys mismatch (0x%016llx != 0x%016llx)",
              (unsigned long long)text_phys,
              (unsigned long long)bi->KernelPhysicalBase);
    }

    // 3. Exercise dynamic map -> translate -> write/readback -> unmap -> free
    //    at the reserved kernel heap base (VMM_KHEAP_BASE).
    UINT64 test_phys = pmm_alloc_page_zero();
    if (test_phys == 0ULL) {
        PANIC("VMM test failed: pmm_alloc_page_zero returned 0");
    }
    if (!vmm_map_page(VMM_KHEAP_BASE, test_phys, VMM_FLAG_WRITE)) {
        PANIC("VMM test failed: vmm_map_page failed");
    }
    if (vmm_virt_to_phys(VMM_KHEAP_BASE) != test_phys) {
        PANIC("VMM test failed: vmm_virt_to_phys mismatch on mapped page");
    }

    volatile UINT64* ptr = (volatile UINT64*)VMM_KHEAP_BASE;
    *ptr = 0x1122334455667788ULL;
    if (*ptr != 0x1122334455667788ULL) {
        PANIC("VMM test failed: readback mismatch on VMM_KHEAP_BASE");
    }

    UINT64 unmapped = vmm_unmap_page(VMM_KHEAP_BASE);
    if (unmapped != test_phys || vmm_virt_to_phys(VMM_KHEAP_BASE) != 0ULL) {
        PANIC("VMM test failed: vmm_unmap_page did not clear mapping");
    }
    pmm_free_page(test_phys);

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("vmm", "[OK] VMM smoke test passed (NULL=unmapped, guard=unmapped, dynmap OK)");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);

    // 4. Smoke-test freestanding string/memory helpers and IRQ dispatcher.
    string_smoke_test();
    irq_smoke_test();

    // 5. Initialize and smoke-test the dynamic kernel heap at VMM_KHEAP_BASE.
    kheap_smoke_test();

    // 6. Initialize platform interrupt controller + timer and test real IRQs.
    time_smoke_test(bi->HhdmOffset);

    // Probe platform resources before starting tasks. This does no disk I/O.
    drivers_init(bi);

    // 7. Initialize scheduler and smoke-test cooperative + preemptive tasks.
    sched_smoke_test();

    // 8. Verify TASK_BLOCKED wait queues, mutex/semaphore handoff, and PMM locking.
    sync_smoke_test(bi->HhdmOffset);

    // 9. Bring up VFS (tmpfs on /, devfs on /dev) and run invariants test.
    vfs_smoke_test();

    // 10. Initialize syscall dispatcher and verify per-task FD table + user guards.
    syscall_smoke_test(bi->HhdmOffset);

    // 11. Run real isolated Ring 3 / EL0 / U-mode smoke tests.
    user_mode_smoke_test(bi->HhdmOffset);

    // 12. Prepare the user programs before giving the console to /bin/sh.
    exec_init(bi->HhdmOffset);
    int user_ready = install_user_bins() && elf64_smoke_test();

    input_init();
    if (!arch_input_init(bi->HhdmOffset)) {
        console_set_color(FB_COLOR_GRAY, FB_COLOR_BLACK);
        klog_warn("boot", "[SKIP] Hardware RX input not yet wired on %s", ARCH_NAME);
        console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    }
    if (user_ready) run_user_shell();
    klog_info("shell", "Switching to kernel recovery shell");
    jShell_run();

    // Optional manual fault-protection tests (uncomment one at a time):
    // *(volatile UINT32*)_rodata_start = 0x1234;
    // *(volatile UINT64*)VMM_KSTACK_GUARD = 0x1234;
    // *(volatile UINT64*)0x0 = 0x1234;
    // { void* df = kmalloc(16); kfree(df); kfree(df); }                    // Double free
    // { UINT8* ov = (UINT8*)kmalloc(16); ov[16] = 0xFF; kfree(ov); }       // Header corruption
    // kfree((void*)0xFFFFFFFFA0000010ULL);                                 // Invalid pointer

    arch_halt_forever();
}


// ==============================================================================
// 6. PHASE 1 ENTRY — BOOTLOADER HANDOFF (_start)
// ==============================================================================

// Placed in .text.prologue so the linker pins _start() at the very beginning of
// the kernel image (matching KernelPhysicalBase). Still runs on the bootloader's
// stack and temporary mappings until the tail handoff to kernel_main().
__attribute__((section(".text.prologue")))
#if defined(__riscv)
void _start(BootInfo* boot_info, UINT64 misa) {
    cpu_caps = cpu_riscv64(misa);
#else
void _start(BootInfo* boot_info) {
#endif
    // Reject mismatched or missing handoff structs before touching any hardware.
    if (!boot_info || boot_info->Magic != JOS_BOOT_MAGIC || boot_info->Version != JOS_BOOT_VERSION) {
        arch_halt_forever();
    }

    // Initialization order matters: console first so faults can print, then CPU
    // exception tables (GDT/IDT, VBAR_EL1, or stvec), then physical allocator.
    console_init(boot_info);
    arch_cpu_init();
    pmm_init(boot_info);

    // Print banner and key handoff parameters provided by the bootloader.
    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("boot", "jOS Kernel Loaded (%s) - Alpha VI.3 storage preview", ARCH_NAME);
    console_set_color(FB_COLOR_GRAY, FB_COLOR_BLACK);
    kprintf("----------------------------------------\n");

    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    kprintf("BootInfo        : %p (v%u, magic 0x%08x)\n",
            boot_info, boot_info->Version, boot_info->Magic);
    kprintf("HHDM Offset     : 0x%016llx\n", boot_info->HhdmOffset);
    kprintf("Kernel PhysBase : 0x%016llx\n", boot_info->KernelPhysicalBase);
    kprintf("Framebuffer     : %ux%u %ubpp pitch=%u fmt=%u phys=0x%016llx\n",
            boot_info->Framebuffer.Width,
            boot_info->Framebuffer.Height,
            boot_info->Framebuffer.Bpp,
            boot_info->Framebuffer.Pitch,
            boot_info->Framebuffer.Format,
            boot_info->Framebuffer.BaseAddress);
    kprintf("ACPI RSDP       : 0x%016llx\n", boot_info->RsdpAddress);
    kprintf("DTB Address     : 0x%016llx\n", boot_info->DtbAddress);

    // Walk the bootloader's MemoryMap via HHDM to sum usable RAM and print up
    // to the first 24 entries so large UEFI maps don't flood the screen.
    const MemoryDescriptor* mmap =
        (const MemoryDescriptor*)(boot_info->HhdmOffset + boot_info->MemoryMap.DescriptorsAddress);
    UINT64 count = boot_info->MemoryMap.DescriptorCount;
    UINT64 usable_pages = 0;

    kprintf("\nMemory Map (%llu entries):\n", count);
    UINT64 limit = (count < 24) ? count : 24;
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type == MEM_USABLE) {
            usable_pages += mmap[i].NumberOfPages;
        }
        if (i < limit) {
            UINT64 start = mmap[i].PhysicalStart;
            UINT64 end   = start + (mmap[i].NumberOfPages * 0x1000ULL);
            kprintf("  [%02llu] 0x%016llx - 0x%016llx (%llu pages) %s\n",
                    i, start, end, mmap[i].NumberOfPages, mem_type_str(mmap[i].Type));
        }
    }
    if (count > limit) {
        kprintf("  ... (%llu more entries omitted)\n", count - limit);
    }

    // 256 pages of 4 KiB equal 1 MiB.
    console_set_color(FB_COLOR_CYAN, FB_COLOR_BLACK);
    kprintf("\nTotal USABLE RAM: %llu MiB (%llu pages)\n", usable_pages / 256ULL, usable_pages);
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("pmm", "[OK] PMM initialized");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    pmm_dump_stats();

    // Smoke-test PMM: single alloc, full zeroed alloc check, HHDM readback,
    // free, 4-page contiguous alloc/write/readback/free, and leak check.
    UINT64 free_before = pmm_get_free_pages();

    UINT64 p1 = pmm_alloc_page();
    UINT64 p2 = pmm_alloc_page_zero();
    if (p1 == 0 || p2 == 0 || p1 == p2) {
        PANIC("PMM test failed: p1=0x%016llx p2=0x%016llx",
              (unsigned long long)p1, (unsigned long long)p2);
    }

    volatile UINT64* v1 = (volatile UINT64*)(boot_info->HhdmOffset + p1);
    volatile UINT64* v2 = (volatile UINT64*)(boot_info->HhdmOffset + p2);
    for (UINT64 i = 0; i < (PAGE_SIZE / sizeof(UINT64)); i++) {
        if (v2[i] != 0ULL) {
            PANIC("PMM test failed: pmm_alloc_page_zero non-zero qword at index %llu",
                  (unsigned long long)i);
        }
    }
    *v1 = 0xCAFEBABE12345678ULL;
    if (*v1 != 0xCAFEBABE12345678ULL) {
        PANIC("PMM test failed: RAM readback mismatch");
    }

    pmm_free_page(p1);
    pmm_free_page(p2);

    UINT64 block = pmm_alloc_pages(4);
    if (block == 0) {
        PANIC("PMM test failed: contiguous alloc(4) returned 0");
    }
    for (UINT64 i = 0; i < 4; i++) {
        volatile UINT64* vp = (volatile UINT64*)(boot_info->HhdmOffset + block + (i * PAGE_SIZE));
        *vp = 0xA000ULL + i;
    }
    for (UINT64 i = 0; i < 4; i++) {
        volatile UINT64* vp = (volatile UINT64*)(boot_info->HhdmOffset + block + (i * PAGE_SIZE));
        if (*vp != 0xA000ULL + i) {
            PANIC("PMM test failed: contiguous page %llu readback mismatch",
                  (unsigned long long)i);
        }
    }
    pmm_free_pages(block, 4);

    if (pmm_get_free_pages() != free_before) {
        PANIC("PMM test failed: page leak (%llu vs %llu)",
              (unsigned long long)pmm_get_free_pages(),
              (unsigned long long)free_before);
    }

    console_set_color(FB_COLOR_GREEN, FB_COLOR_BLACK);
    klog_info("pmm", "[OK] PMM smoke test passed");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);

    // Copy BootInfo into permanent kernel .bss, build and activate strict page
    // tables, then pivot onto the guarded kernel stack and never return here.
    g_boot_info = *boot_info;
    vmm_init(&g_boot_info);
    arch_switch_stack_and_call(vmm_get_kernel_stack_top(), kernel_main, &g_boot_info);
}
