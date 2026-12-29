// File: ./src/kernel/arch/x86_64/idt.h
// ==============================================================================
// jOS x86_64 Interrupt Descriptor Table (IDT) Header
// Target:      x86_64 (Ring 0 Long-Mode Kernel)
// Description: Declares the exact memory layout of the register frame pushed
//              onto the stack by the CPU and isr.S when an exception fires,
//              plus the IDT setup and C diagnostic dispatch entry points.
// ==============================================================================

#ifndef X86_64_IDT_H
#define X86_64_IDT_H

#include <bootinfo.h>


// ==============================================================================
// 0. INTERRUPT FRAME LAYOUT (ABI CONTRACT WITH isr.S & HARDWARE)
// ==============================================================================
// Fields appear from lowest stack address (RSP passed to C) to highest address,
// mirroring the push order in reverse:
//   1. Hardware iretq frame (pushed automatically by CPU on interrupt entry)
//   2. Vector number and error code (pushed by ISR_NOERR / ISR_ERR macro)
//   3. General-purpose registers (pushed by isr_common, rax first, r15 last)

typedef struct __attribute__((packed)) {
    // Saved by isr_common (r15 sits at the lowest address / top of stack).
    UINT64 r15, r14, r13, r12, r11, r10, r9, r8;
    UINT64 rbp, rdi, rsi, rdx, rcx, rbx, rax;

    // Pushed by the per-vector stub (dummy 0 error_code if hardware omits one).
    UINT64 vector;
    UINT64 error_code;

    // Pushed automatically by x86_64 hardware (all 5 are always pushed in 64-bit
    // mode, even when no privilege ring transition occurred).
    UINT64 rip, cs, rflags, rsp, ss;
} InterruptFrame;


// ==============================================================================
// 1. IDT SUBSYSTEM ENTRY POINTS
// ==============================================================================

// Clears all 256 IDT slots, populates exception gates 0..31 (routing #DF vector 8
// through TSS IST1), and loads the table into IDTR via LIDT.
void idt_init(void);

// Decodes the caught exception (plus CR2 flags for Page Fault #PF) and dumps
// CPU registers via kprintf() before halting inside panic_end().
void x86_64_exception_dispatch(InterruptFrame* frame);

#endif