// File: ./src/kernel/arch/aarch64/exceptions.h
// ==============================================================================
// jOS AArch64 Exception Handling Header
// Target:      AArch64 (EL1 Kernel)
// Description: Declares the exact memory layout of the register snapshot pushed
//              onto the stack by vectors.S when an exception fires, along with
//              the C setup and diagnostic dispatch entry points.
// ==============================================================================

#ifndef AARCH64_EXCEPTIONS_H
#define AARCH64_EXCEPTIONS_H

#include <bootinfo.h>


// ==============================================================================
// 0. SAVED EXCEPTION FRAME LAYOUT (ABI CONTRACT WITH vectors.S)
// ==============================================================================
// Every field offset below MUST match the stp/ldp offsets in vectors.S byte
// for byte. Total size is 304 bytes (19 * 16), keeping the stack pointer
// 16-byte aligned as mandated by the AArch64 architecture when accessing SP.

typedef struct {
    // General-purpose caller/callee registers X0..X29 (30 * 8 = 240 bytes).
    UINT64 x[30];     // offset 0..239

    // Link Register (X30): holds the return address of the interrupted function.
    UINT64 lr;        // offset 240

    // Original stack pointer value captured right before reserving this frame.
    UINT64 sp;        // offset 248

    // Exception Link Register: virtual PC address where the exception occurred
    // (or the instruction to return to after handling an interrupt).
    UINT64 elr_el1;   // offset 256

    // Saved Program Status Register: CPU mode, ALU flags, and DAIF mask active
    // right before the exception was taken.
    UINT64 spsr_el1;  // offset 264

    // Exception Syndrome Register: encodes the Exception Class (EC, bits 31..26)
    // and detailed Instruction Specific Syndrome (ISS, bits 24..0).
    UINT64 esr_el1;   // offset 272

    // Fault Address Register: holds the offending virtual address on data aborts,
    // instruction aborts, and alignment faults.
    UINT64 far_el1;   // offset 280

    // Vector table slot index (0..15) indicating EL source and exception type.
    UINT64 vector_id; // offset 288

    // Explicit 8-byte padding so sizeof(Aa64ExceptionFrame) == 304 (16-byte aligned).
    UINT64 reserved;  // offset 296
} Aa64ExceptionFrame;


// ==============================================================================
// 1. EXCEPTION SUBSYSTEM ENTRY POINTS
// ==============================================================================

// Points VBAR_EL1 at the 2 KiB-aligned aa64_vectors table in vectors.S.
void aa64_exceptions_init(void);

// Receives the saved register frame from vectors.S (passed in X0 per AAPCS64),
// decodes the ARM64 fault syndrome, dumps CPU state, and halts via panic_end().
void aa64_exception_dispatch(Aa64ExceptionFrame* frame);

#endif