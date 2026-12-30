// File: ./src/kernel/arch/cpu.h
// ==============================================================================
// jOS Architecture CPU Control Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the minimal CPU control interface shared across x86_64,
//              AArch64, and RISC-V 64. Keeps core kernel code (such as panic.c,
//              irq.c, time.c, and kernel.c) decoupled from privileged
//              instructions and architecture-specific calling conventions.
// ==============================================================================

#ifndef ARCH_CPU_H
#define ARCH_CPU_H

#include <bootinfo.h>

#if defined(__aarch64__)
#define ARCH_NAME "aarch64"
#elif defined(__x86_64__)
#define ARCH_NAME "x86_64"
#elif defined(__riscv) || defined(__riscv__)
#define ARCH_NAME "riscv64"
#else
#error "Unsupported architecture"
#endif


// ==============================================================================
// 0. CORE CPU LIFECYCLE AND INTERRUPT CONTROL
// ==============================================================================

// Configures CPU-level trap/exception handling (e.g. GDT/IDT on x86_64,
// VBAR_EL1 on AArch64, stvec on RISC-V) while keeping interrupts masked.
void arch_cpu_init(void);

// Called with interrupts disabled when switching to a new task.
void arch_set_kernel_stack(UINT64 top);

// Disables maskable hardware interrupts on the current CPU core so critical
// paths (such as kernel panic output) cannot be preempted or interleaved.
void arch_disable_interrupts(void);

// Enables maskable hardware interrupts on the current CPU core
// (sti on x86_64, DAIF.I clear on AArch64, sstatus.SIE set on RISC-V).
void arch_enable_interrupts(void);

// Saves the current interrupt-mask state, disables maskable interrupts on this
// core, and returns the opaque state token for arch_irq_restore().
UINT64 arch_irq_save(void);

// Restores the interrupt-mask state previously returned by arch_irq_save().
// Safe to nest inside already-disabled critical sections.
void arch_irq_restore(UINT64 flags);

// Executes a single low-power wait until the next interrupt arrives
// (hlt on x86_64, wfi on AArch64 and RISC-V).
void arch_wait_for_interrupt(void);

// Masks interrupts and puts the CPU into an infinite low-power halt loop.
// 'noreturn' tells the compiler execution never resumes after this call.
__attribute__((noreturn)) void arch_halt_forever(void);


// ==============================================================================
// 1. STACK PIVOT HANDOFF
// ==============================================================================

// Switches the hardware stack pointer to 'new_sp' (16-byte aligned top of the
// new stack) and invokes entry(arg) without ever returning to the caller.
// Used after vmm_init() to transition off the bootloader's temporary stack
// onto the kernel's guarded virtual stack.
__attribute__((noreturn))
void arch_switch_stack_and_call(UINT64 new_sp, void (*entry)(void*), void* arg);

#endif
