// File: ./src/kernel/arch/riscv64/cpu.c
// ==============================================================================
// jOS RISC-V 64 CPU Control Implementation
// Target:      RISC-V 64 (S-mode Kernel)
// Description: Implements the generic arch/cpu.h control hooks using privileged
//              supervisor CSR operations (sstatus.SIE masking/restore) and WFI.
//              Note: arch_switch_stack_and_call() is implemented in trap.S
//              because changing SP safely requires pure assembly.
// ==============================================================================

#include <arch/capabilities.h>
#include <arch/cpu.h>
#include <arch/riscv64/trap.h>


// ==============================================================================
// 0. INITIALIZATION AND INTERRUPT MASKING
// ==============================================================================

extern void arch_fpu_reset(void);

static void fpu_init_cpu(void) {
    // sstatus.FS (bits [14:13]) = 0b11 (Dirty / enabled) before touching fcsr.
    UINT64 fs_dirty = 0x6000ULL;
    __asm__ volatile("csrs sstatus, %0" : : "r"(fs_dirty) : "memory");
    UINT64 status;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    if (status & fs_dirty) arch_fpu_reset();
    else cpu_caps.fp = CPU_FP_NONE;
}


// Silences supervisor interrupts first, then installs the S-mode trap handler
// in stvec so any subsequent exception or unexpected IRQ dumps state cleanly.
void arch_cpu_init(void) {
    arch_disable_interrupts();
    riscv64_trap_init();
    if (cpu_caps.fp) fpu_init_cpu();
}

// Clears bit 1 (0x2 = SIE, Supervisor Interrupt Enable) in the sstatus CSR.
// 'csrc' performs an atomic read-modify-write clear; the "memory" clobber
// stops the compiler from reordering memory accesses across this boundary.
void arch_disable_interrupts(void) {
    __asm__ __volatile__("csrc sstatus, 0x2" : : : "memory");
}

// Sets bit 1 (0x2 = SIE) in sstatus to allow enabled supervisor interrupts.
void arch_enable_interrupts(void) {
    __asm__ __volatile__("csrs sstatus, 0x2" : : : "memory");
}

// Atomically reads the previous sstatus CSR value and clears SIE (bit 1).
UINT64 arch_irq_save(void) {
    UINT64 sstatus;
    __asm__ __volatile__("csrrci %0, sstatus, 0x2" : "=r"(sstatus) : : "memory");
    return sstatus;
}

// Restores only sstatus.SIE (bit 1) from the token returned by arch_irq_save(),
// leaving unrelated supervisor status flags (SPP, SPIE, FS, etc.) untouched.
void arch_irq_restore(UINT64 flags) {
    if (flags & 0x2ULL) {
        __asm__ __volatile__("csrs sstatus, 0x2" : : : "memory");
    } else {
        __asm__ __volatile__("csrc sstatus, 0x2" : : : "memory");
    }
}


// ==============================================================================
// 1. IDLE WAIT AND PERMANENT HALT
// ==============================================================================

// Hints the hart to sleep until an interrupt becomes pending.
// The "memory" clobber prevents caching reads across the interrupt window.
void arch_wait_for_interrupt(void) {
    __asm__ __volatile__("wfi" : : : "memory");
}

// Masks supervisor interrupts and parks the hart (hardware thread) using WFI
// (Wait For Interrupt). The enclosing while(1) is required because WFI is
// only a hint and may return even when interrupts remain disabled.
__attribute__((noreturn))
void arch_halt_forever(void) {
    arch_disable_interrupts();
    while (1) {
        __asm__ __volatile__("wfi");
    }
}

// The trap path manages the kernel stack directly.
void arch_set_kernel_stack(UINT64 top) {
    (void)top;
}
