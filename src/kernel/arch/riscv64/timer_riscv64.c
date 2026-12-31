// File: ./src/kernel/arch/riscv64/timer_riscv64.c
// ==============================================================================
// jOS RISC-V 64 Timer Backend (S-mode Timer Interrupt, IRQ 5)
// Target:      RISC-V 64 (QEMU 'virt', S-mode with CLINT or Sstc)
// Description: Drives periodic OS ticks using the standard Supervisor Timer
//              Interrupt (scause = IRQ | 5). Reads the monotonic time counter
//              via 'rdtime' and re-arms the next deadline using CLINT mtimecmp0
//              (0x02004000).
// ==============================================================================

#include <arch/time.h>
#include <arch/irq.h>
#include <lib/kprintf.h>
#include <lib/panic.h>

// Standard RISC-V Supervisor Timer Interrupt cause code (scause bits [62:0]).
#define RV_IRQ_STIMER        5U

// sie.STIE (bit 5): Supervisor Timer Interrupt Enable.
#define RV_SIE_STIE          (1ULL << 5)

// QEMU 'virt' CLINT MMIO addresses (hart 0) and standard 10 MHz timebase.
#define RV_CLINT_MTIMECMP0   0x02004000ULL
#define RV_CLINT_MTIME       0x0200BFF8ULL
#define RV_TIMEBASE_HZ       10000000ULL

static UINT64 g_ticks_per_irq = 0ULL;
static UINT64 g_next_deadline = 0ULL;

static inline UINT64 read_rdtime(void) {
    UINT64 t;
    __asm__ __volatile__("rdtime %0" : "=r"(t));
    return t;
}

// Sstc Supervisor Time Compare CSR (0x14D). Writing a future deadline clears
// the pending STIP (scause = IRQ | 5) line directly from S-mode.
static inline void write_stimecmp(UINT64 val) {
    __asm__ __volatile__("csrw 0x14D, %0" : : "r"(val) : "memory");
}

static inline void enable_stie(void) {
    __asm__ __volatile__("csrs sie, %0" : : "r"(RV_SIE_STIE) : "memory");
}

static void rv_timer_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    time_tick_increment();

    UINT64 now = read_rdtime();
    g_next_deadline += g_ticks_per_irq;
    if (g_next_deadline <= now) {
        g_next_deadline = now + g_ticks_per_irq;
    }

    // Re-arm the comparator to clear the pending timer interrupt line.
    write_stimecmp(g_next_deadline);
}

int time_arch_init(UINT64 hhdm_offset, UINT32 tick_hz) {
    g_ticks_per_irq = RV_TIMEBASE_HZ / (UINT64)tick_hz;

    if (g_ticks_per_irq == 0ULL) {
        PANIC("TIMER (RISC-V 64): invalid tick_hz=%u for %llu Hz timebase",
              tick_hz, (unsigned long long)RV_TIMEBASE_HZ);
    }

    if (!irq_register(RV_IRQ_STIMER, rv_timer_irq_handler, 0)) {
        PANIC("TIMER (RISC-V 64): failed to register IRQ %u", RV_IRQ_STIMER);
    }

    g_next_deadline = read_rdtime() + g_ticks_per_irq;
    write_stimecmp(g_next_deadline);

    // Enable Supervisor Timer Interrupt in 'sie' (globally gated by sstatus.SIE
    // until kernel_main() calls arch_enable_interrupts()).
    enable_stie();

    boot_trace("[OK] RISC-V 64 timer armed (freq=%llu Hz, tick=%u Hz, irq=%u, step=%llu)\n",
            (unsigned long long)RV_TIMEBASE_HZ,
            tick_hz,
            RV_IRQ_STIMER,
            (unsigned long long)g_ticks_per_irq);
    return 1;
}

UINT64 time_arch_read_counter(void) {
    return read_rdtime();
}

UINT64 time_arch_get_freq_hz(void) {
    return RV_TIMEBASE_HZ;
}

UINT32 time_arch_get_irq(void) {
    return RV_IRQ_STIMER;
}