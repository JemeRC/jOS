// File: ./src/kernel/arch/x86_64/cpu.c
// ==============================================================================
// jOS x86_64 CPU Control Implementation
// Target:      x86_64 (Ring 0 Long-Mode Kernel)
// Description: Implements the generic arch/cpu.h control hooks using privileged
//              x86_64 instructions (CLI/STI interrupt masking, RFLAGS.IF
//              save/restore, and HLT idle).
//              Note: arch_switch_stack_and_call() is implemented in isr.S
//              because switching RSP safely requires pure assembly.
// ==============================================================================

#include <arch/capabilities.h>
#include <arch/cpu.h>
#include <arch/x86_64/gdt.h>
#include <arch/x86_64/idt.h>


// ==============================================================================
// 0. INITIALIZATION AND INTERRUPT MASKING
// ==============================================================================

extern void x86_syscall_entry(void);

void arch_set_kernel_stack(UINT64 top) {
    gdt_set_rsp0(top);
}

static void write_msr(UINT32 reg, UINT64 value) {
    __asm__ volatile("wrmsr" : : "c"(reg), "a"((UINT32)value),
                     "d"((UINT32)(value >> 32)) : "memory");
}

static void syscall_init_cpu(void) {
    UINT32 lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xc0000080U));
    write_msr(0xc0000081U, ((UINT64)GDT_KERNEL_CODE << 32) |
                          ((UINT64)GDT_USER_DATA << 48)); // STAR
    write_msr(0xc0000082U, (UINT64)x86_syscall_entry);   // LSTAR
    // Clear TF, IF, DF, IOPL, NT, RF and AC before touching the stack.
    write_msr(0xc0000084U, 0x57700U);
    write_msr(0xc0000080U, ((UINT64)hi << 32) | lo | 1U); // EFER.SCE
}

static void fpu_init_cpu(void) {
    UINT64 cr0, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~((1ULL << 2) | (1ULL << 3));   // Clear EM (2) and TS (3)
    cr0 |=  ((1ULL << 1) | (1ULL << 5));   // Set MP (1) and NE (5)
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9) | (1ULL << 10);     // Set OSFXSR (9) and OSXMMEXCPT (10)
    __asm__ volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");

    UINT32 mxcsr = 0x1F80U;
    __asm__ volatile("fninit" : : : "memory");
    __asm__ volatile("ldmxcsr %0" : : "m"(mxcsr) : "memory");
}

// Masks hardware interrupts first, then installs our own GDT/TSS before the IDT.
// Order matters: IDT gates reference GDT_KERNEL_CODE (0x08), and the Double
// Fault vector (#DF, vector 8) relies on IST1 inside the TSS loaded by gdt_init().
void arch_cpu_init(void) {
    arch_disable_interrupts();
    UINT32 eax = 1U, ecx, edx;
    __asm__ volatile("cpuid" : "+a"(eax), "=c"(ecx), "=d"(edx) : : "rbx");
    cpu_caps = cpu_x86_64(ecx, edx);
    if (cpu_caps.fp) fpu_init_cpu();
    gdt_init();
    idt_init();
    syscall_init_cpu();
}

// Clears the Interrupt Flag (IF) in RFLAGS to ignore maskable external IRQs.
// Non-maskable interrupts (NMI) and synchronous CPU exceptions still fire.
// The "memory" clobber prevents reordering memory ops across this boundary.
void arch_disable_interrupts(void) {
    __asm__ __volatile__("cli" : : : "memory");
}

// Sets the Interrupt Flag (IF) in RFLAGS to accept maskable external IRQs.
// Note: STI takes effect after the instruction immediately following it.
void arch_enable_interrupts(void) {
    __asm__ __volatile__("sti" : : : "memory");
}

// Saves RFLAGS on the stack, pops it into a GPR, and clears IF atomically
// relative to local execution so critical sections can nest safely.
// Requires kernel builds to disable the System V red zone (-mno-red-zone).
UINT64 arch_irq_save(void) {
    UINT64 flags;
    __asm__ __volatile__(
        "pushfq\n\t"
        "popq %0\n\t"
        "cli"
        : "=r"(flags)
        :
        : "memory"
    );
    return flags;
}

// Restores only RFLAGS.IF (bit 9) rather than rewriting all flags via popfq,
// avoiding accidental changes to unrelated state bits (DF, AC, IOPL, etc.).
void arch_irq_restore(UINT64 flags) {
    if (flags & (1ULL << 9)) {
        __asm__ __volatile__("sti" : : : "memory");
    } else {
        __asm__ __volatile__("cli" : : : "memory");
    }
}


// ==============================================================================
// 1. IDLE WAIT AND PERMANENT HALT
// ==============================================================================

// Puts the core in a low-power halt state until the next unmasked interrupt
// (or NMI/reset) arrives. The "memory" clobber stops caching reads across wake.
void arch_wait_for_interrupt(void) {
    __asm__ __volatile__("hlt" : : : "memory");
}

// Disables maskable interrupts and halts the core via HLT. The surrounding
// while(1) guarantees we stay parked even if an NMI wakes the processor up.
__attribute__((noreturn))
void arch_halt_forever(void) {
    arch_disable_interrupts();
    while (1) {
        __asm__ __volatile__("hlt");
    }
}
