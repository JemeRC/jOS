// File: ./src/kernel/arch/aarch64/cpu.c
// ==============================================================================
// jOS AArch64 CPU Control Implementation
// Target:      AArch64 (EL1 Kernel)
// Description: Implements the generic arch/cpu.h control hooks using ARMv8-A
//              privileged instructions (DAIF interrupt masking/restore and WFI).
//              Note: arch_switch_stack_and_call() is implemented in vectors.S
//              because changing SP safely requires pure assembly.
// ==============================================================================

#include <arch/capabilities.h>
#include <arch/cpu.h>
#include <arch/aarch64/exceptions.h>


// ==============================================================================
// 0. INITIALIZATION AND INTERRUPT MASKING
// ==============================================================================

extern void arch_fpu_reset(void);

static void fpu_init_cpu(void) {
    UINT64 cpacr;
    __asm__ volatile("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= (3ULL << 20);                 // FPEN = 0b11 (allow EL1 + EL0)
    __asm__ volatile("msr cpacr_el1, %0\n\tisb" : : "r"(cpacr) : "memory");
    arch_fpu_reset();
}

// Silences all asynchronous exceptions/interrupts first, then installs the
// EL1 vector table so any subsequent fault lands cleanly in our panic handler.
void arch_cpu_init(void) {
    arch_disable_interrupts();
    UINT64 pfr0, isar0;
    __asm__ volatile("mrs %0, id_aa64pfr0_el1" : "=r"(pfr0));
    __asm__ volatile("mrs %0, id_aa64isar0_el1" : "=r"(isar0));
    cpu_caps = cpu_aarch64(pfr0, isar0);
    if (cpu_caps.fp) fpu_init_cpu();
    aa64_exceptions_init();
}

// Masks all four interrupt classes in PSTATE's DAIF register via immediate 0xf:
//   bit 3 (0x8) = D (Debug exceptions)
//   bit 2 (0x4) = A (SError / asynchronous external aborts)
//   bit 1 (0x2) = I (IRQ — standard hardware interrupts)
//   bit 0 (0x1) = F (FIQ — fast hardware interrupts)
// The "memory" clobber prevents the compiler from reordering memory accesses
// across the interrupt-disable boundary.
void arch_disable_interrupts(void) {
    __asm__ __volatile__("msr daifset, #0xf" : : : "memory");
}

// Unmasks only IRQ (#2 = bit 7 'I' in PSTATE.DAIF), leaving D/A/F untouched.
void arch_enable_interrupts(void) {
    __asm__ __volatile__("msr daifclr, #2" : : : "memory");
}

// Snapshots the full DAIF register and masks standard IRQs (#2).
UINT64 arch_irq_save(void) {
    UINT64 daif;
    __asm__ __volatile__(
        "mrs %0, daif\n\t"
        "msr daifset, #2"
        : "=r"(daif)
        :
        : "memory"
    );
    return daif;
}

// Restores the exact DAIF state captured by arch_irq_save() (preserving D/A/F
// as well as the previous IRQ mask bit).
void arch_irq_restore(UINT64 flags) {
    __asm__ __volatile__("msr daif, %0" : : "r"(flags) : "memory");
}


// ==============================================================================
// 1. IDLE WAIT AND PERMANENT HALT
// ==============================================================================

// Waits in low-power state until an interrupt or wake-up event occurs.
// The "memory" clobber prevents caching reads across the interrupt window.
void arch_wait_for_interrupt(void) {
    __asm__ __volatile__("wfi" : : : "memory");
}

// Disables interrupts and parks the core using WFI (Wait For Interrupt).
// Because certain wake-up events (even masked interrupts) can still resume
// execution after WFI, the surrounding while(1) guarantees we never fall out.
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
