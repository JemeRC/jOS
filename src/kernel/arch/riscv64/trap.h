// File: ./src/kernel/arch/riscv64/trap.h
// ==============================================================================
// jOS RISC-V 64 Trap Handling Header
// Target:      RISC-V 64 (S-mode Kernel)
// Description: Declares the exact memory layout of the register snapshot pushed
//              onto the stack by trap.S when a trap (exception or interrupt)
//              occurs, along with the C setup and diagnostic dispatch routines.
// ==============================================================================

#ifndef RISCV64_TRAP_H
#define RISCV64_TRAP_H

#include <bootinfo.h>


// ==============================================================================
// 0. SAVED TRAP FRAME LAYOUT (ABI CONTRACT WITH trap.S)
// ==============================================================================
// Every field offset below MUST match the sd/ld offsets in trap.S byte for
// byte. Total size is 288 bytes (18 * 16), keeping the stack pointer 16-byte
// aligned as required by the RISC-V LP64 calling convention.

typedef struct {
    // All 32 general-purpose integer registers x0..x31 (32 * 8 = 256 bytes).
    // Slot 0 stores hardwired zero (x0); slot 2 stores the original pre-trap SP.
    UINT64 regs[32];  // offset 0..255

    // Supervisor Exception Program Counter: virtual PC of the instruction
    // that triggered the exception (or next instruction for interrupts).
    UINT64 sepc;      // offset 256

    // Supervisor Status Register: captures prior privilege mode (SPP) and
    // interrupt-enable flags (SIE/SPIE) active right before the trap fired.
    UINT64 sstatus;   // offset 264

    // Supervisor Cause Register: bit 63 = 1 for interrupts, 0 for exceptions;
    // bits [62:0] hold the numeric exception or interrupt cause code.
    UINT64 scause;    // offset 272

    // Supervisor Trap Value: auxiliary fault info (typically the offending
    // virtual address on page/access/alignment faults, or opcode on illegal insn).
    UINT64 stval;     // offset 280
} RiscvTrapFrame;


// ==============================================================================
// 1. TRAP SUBSYSTEM ENTRY POINTS
// ==============================================================================

// Configures sscratch and stvec (Direct mode) to route S-mode traps to trap.S.
void riscv64_trap_init(void);

// Receives the saved register frame from trap.S (passed in a0 per LP64 ABI),
// decodes scause/sepc/stval, dumps all 32 GPRs, and halts via panic_end().
void riscv64_trap_dispatch(RiscvTrapFrame* frame);

#endif