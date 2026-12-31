// File: ./src/kernel/arch/aarch64/timer_aarch64.c
// ==============================================================================
// jOS AArch64 Generic Timer Backend (Virtual Timer CNTV)
// Target:      AArch64 (ARMv8-A EL1 + GICv2)
// Description: Drives periodic OS ticks using the ARM Generic Virtual Timer
//              (PPI 27, CNTV_CVAL_EL0 / CNTV_CTL_EL0 / CNTVCT_EL0). Uses
//              absolute CompareValue stepping to stay drift-free, snaps forward
//              after host stalls, and issues an ISB after updating CNTV_CVAL_EL0
//              so the level-sensitive IRQ line deasserts before GICC_EOIR.
// ==============================================================================

#include <arch/time.h>
#include <arch/irq.h>
#include <arch/aarch64/gicv2.h>
#include <lib/kprintf.h>
#include <lib/panic.h>

// Standard ARM Generic Timer Virtual Timer PPI interrupt ID (ARM BSA / QEMU virt).
#define AA64_IRQ_CNTV       27U

// CNTV_CTL_EL0 control bits: bit 0 = ENABLE, bit 1 = IMASK (0 = unmasked).
#define CNTV_CTL_ENABLE     (1ULL << 0)

static UINT64 g_cntfrq        = 0ULL;
static UINT64 g_ticks_per_irq = 0ULL;
static UINT64 g_next_cval     = 0ULL;

static inline UINT64 read_cntfrq(void) {
    UINT64 v;
    __asm__ __volatile__("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}

static inline UINT64 read_cntvct(void) {
    UINT64 v;
    // ISB prevents speculative/out-of-order counter reads relative to caller code.
    __asm__ __volatile__(
        "isb\n\t"
        "mrs %0, cntvct_el0"
        : "=r"(v)
        :
        : "memory"
    );
    return v;
}

static inline void write_cntv_cval(UINT64 cval) {
    __asm__ __volatile__(
        "msr cntv_cval_el0, %0\n\t"
        "isb"
        :
        : "r"(cval)
        : "memory"
    );
}

static inline void write_cntv_ctl(UINT64 ctl) {
    __asm__ __volatile__(
        "msr cntv_ctl_el0, %0\n\t"
        "isb"
        :
        : "r"(ctl)
        : "memory"
    );
}

static void aa64_timer_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    time_tick_increment();

    UINT64 now = read_cntvct();
    g_next_cval += g_ticks_per_irq;
    // Recover cleanly if host scheduling jitter stalled QEMU past one period.
    if (g_next_cval <= now) {
        g_next_cval = now + g_ticks_per_irq;
    }
    // Writing a future CVAL clears ISTATUS; the ISB inside write_cntv_cval()
    // guarantees the line drops before gicv2_handle_irq() writes GICC_EOIR.
    write_cntv_cval(g_next_cval);
}

int time_arch_init(UINT64 hhdm_offset, UINT32 tick_hz) {
    gicv2_init(hhdm_offset);

    // Mask CNTV before registering and programming so no stale AAVMF timer
    // condition can assert during setup.
    write_cntv_ctl(0ULL);

    g_cntfrq = read_cntfrq();
    if (g_cntfrq == 0ULL || g_cntfrq < (UINT64)tick_hz) {
        PANIC("TIMER (AArch64): invalid CNTFRQ_EL0=%llu for tick_hz=%u",
              (unsigned long long)g_cntfrq, tick_hz);
    }

    g_ticks_per_irq = g_cntfrq / (UINT64)tick_hz;

    if (!irq_register(AA64_IRQ_CNTV, aa64_timer_irq_handler, 0)) {
        PANIC("TIMER (AArch64): failed to register IRQ %u", AA64_IRQ_CNTV);
    }

    g_next_cval = read_cntvct() + g_ticks_per_irq;
    write_cntv_cval(g_next_cval);
    write_cntv_ctl(CNTV_CTL_ENABLE);

    gicv2_set_priority(AA64_IRQ_CNTV, 0x80U);
    gicv2_enable_irq(AA64_IRQ_CNTV);

    boot_trace("[OK] AArch64 CNTV timer armed (freq=%llu Hz, tick=%u Hz, irq=%u, step=%llu)\n",
            (unsigned long long)g_cntfrq,
            tick_hz,
            AA64_IRQ_CNTV,
            (unsigned long long)g_ticks_per_irq);
    return 1;
}

UINT64 time_arch_read_counter(void) {
    return read_cntvct();
}

UINT64 time_arch_get_freq_hz(void) {
    return g_cntfrq;
}

UINT32 time_arch_get_irq(void) {
    return AA64_IRQ_CNTV;
}