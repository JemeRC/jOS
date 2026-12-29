// File: ./src/kernel/arch/time.h
// ==============================================================================
// jOS Portable Time & Timer Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the unified tick/monotonic clock API implemented over
//              architecture backends (ARM Generic Timer on AArch64; future
//              CLINT/SBI on RISC-V 64 and APIC/HPET on x86_64).
// ==============================================================================

#ifndef ARCH_TIME_H
#define ARCH_TIME_H

#include <bootinfo.h>

// Initializes the platform interrupt controller + periodic timer backend at
// 'tick_hz' Hz (leaving CPU interrupts globally masked until the caller invokes
// arch_enable_interrupts()). Returns 1 if initialized, 0 if unsupported on target.
int    time_init(UINT64 hhdm_offset, UINT32 tick_hz);

// Returns 1 if a hardware timer backend is active.
int    time_is_ready(void);

// Returns periodic timer tick count accumulated since time_init().
UINT64 time_get_ticks(void);

// Returns the configured periodic tick frequency (Hz) and counter frequency (Hz).
UINT32 time_get_tick_hz(void);
UINT64 time_get_freq_hz(void);

// Returns the IRQ/INTID line used by the active periodic timer backend.
UINT32 time_get_irq(void);

// Returns monotonic elapsed milliseconds / microseconds since time_init().
UINT64 time_get_ms(void);
UINT64 time_get_us(void);

// Busy-waits using the monotonic counter (safe with interrupts disabled).
void   time_delay_us(UINT64 us);

// Sleeps using arch_wait_for_interrupt() until 'ms' milliseconds have elapsed.
// Requires hardware interrupts (and the periodic timer) to be enabled!
void   time_sleep_ms(UINT64 ms);

// ---- Architecture backend hooks (implemented per target) ----
int    time_arch_init(UINT64 hhdm_offset, UINT32 tick_hz);
UINT64 time_arch_read_counter(void);
UINT64 time_arch_get_freq_hz(void);
UINT32 time_arch_get_irq(void);

// Called by the architecture timer IRQ handler on each periodic tick.
void   time_tick_increment(void);

#endif