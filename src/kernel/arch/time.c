// File: ./src/kernel/arch/time.c
// ==============================================================================
// jOS Portable Time & Timer Core
// Target:      Architecture-agnostic (Kernel)
// Description: Implements monotonic time conversions (overflow-safe quotient +
//              remainder math), busy-wait delays, and WFI/HLT sleep over the
//              per-architecture time_arch_* hooks. Provides weak fallback stubs
//              so architectures without a timer backend still build cleanly.
// ==============================================================================

#include <arch/time.h>
#include <arch/cpu.h>
#include <arch/irq.h>

static volatile UINT64 g_ticks      = 0ULL;
static UINT64          g_start_cnt  = 0ULL;
static UINT64          g_freq_hz    = 0ULL;
static UINT32          g_tick_hz    = 0U;
static int             g_time_ready = 0;

// Weak fallback hooks for targets pending Phase 2 timer backends (x86_64/rv64).
__attribute__((weak)) int time_arch_init(UINT64 hhdm_offset, UINT32 tick_hz) {
    (void)hhdm_offset;
    (void)tick_hz;
    return 0;
}

__attribute__((weak)) UINT64 time_arch_read_counter(void) { return 0ULL; }
__attribute__((weak)) UINT64 time_arch_get_freq_hz(void)  { return 0ULL; }
__attribute__((weak)) UINT32 time_arch_get_irq(void)      { return 0xFFFFFFFFU; }

int time_init(UINT64 hhdm_offset, UINT32 tick_hz) {
    if (tick_hz == 0U) return 0;

    g_ticks      = 0ULL;
    g_time_ready = 0;

    if (!time_arch_init(hhdm_offset, tick_hz)) {
        return 0;
    }

    g_freq_hz = time_arch_get_freq_hz();
    if (g_freq_hz == 0ULL) {
        return 0;
    }

    g_tick_hz    = tick_hz;
    g_start_cnt  = time_arch_read_counter();
    g_time_ready = 1;
    return 1;
}

int time_is_ready(void) {
    return g_time_ready;
}

__attribute__((weak)) void sched_on_tick(void) {}

void time_tick_increment(void) {
    g_ticks++;
    sched_on_tick();
}

UINT64 time_get_ticks(void) {
    UINT64 flags = arch_irq_save();
    UINT64 t = g_ticks;
    arch_irq_restore(flags);
    return t;
}

UINT32 time_get_tick_hz(void) {
    return g_tick_hz;
}

UINT64 time_get_freq_hz(void) {
    return g_freq_hz;
}

UINT32 time_get_irq(void) {
    return time_arch_get_irq();
}

UINT64 time_get_ms(void) {
    if (!g_time_ready || g_freq_hz == 0ULL) return 0ULL;
    UINT64 delta = time_arch_read_counter() - g_start_cnt;
    UINT64 sec   = delta / g_freq_hz;
    UINT64 rem   = delta % g_freq_hz;
    return (sec * 1000ULL) + ((rem * 1000ULL) / g_freq_hz);
}

UINT64 time_get_us(void) {
    if (!g_time_ready || g_freq_hz == 0ULL) return 0ULL;
    UINT64 delta = time_arch_read_counter() - g_start_cnt;
    UINT64 sec   = delta / g_freq_hz;
    UINT64 rem   = delta % g_freq_hz;
    return (sec * 1000000ULL) + ((rem * 1000000ULL) / g_freq_hz);
}

void time_delay_us(UINT64 us) {
    if (!g_time_ready || g_freq_hz == 0ULL || us == 0ULL) return;
    UINT64 start = time_arch_read_counter();
    UINT64 whole_sec = us / 1000000ULL;
    UINT64 rem_us    = us % 1000000ULL;
    // Round up the fractional second without overflowing the product.
    UINT64 tail = rem_us * (g_freq_hz / 1000000ULL) +
        (rem_us * (g_freq_hz % 1000000ULL) + 999999ULL) / 1000000ULL;
    // The first counter transition can happen immediately after sampling.
    UINT64 wait_cnt = ~0ULL;
    if (whole_sec <= (~0ULL - tail - 1ULL) / g_freq_hz)
        wait_cnt = whole_sec * g_freq_hz + tail + 1ULL;
    while ((time_arch_read_counter() - start) < wait_cnt) {
        __asm__ __volatile__("" : : : "memory");
    }
}

void time_sleep_ms(UINT64 ms) {
    if (!g_time_ready || ms == 0ULL) return;
    UINT64 start_ms = time_get_ms();
    UINT64 target   = start_ms + ms;
    if (target < start_ms) {
        target = ~0ULL;
    }
    while (time_get_ms() < target) {
        arch_wait_for_interrupt();
    }
}
