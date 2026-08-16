// File: ./src/boot/arm64/stage1.s
// ==============================================================================
// jOS Stage 1 Bootloader Entry Point (AArch64)
// Target:      ARMv8-A (64-bit Execution State / EL1)
// Description: Low-level assembly entry point; initializes stack pointer,
//              zero-clears BSS memory region, and calls stage2_main C entry.
// ==============================================================================

.section .text.prologue          // Place assembly prologue in dedicated start section
.global _start                   // Export _start entry symbol for linker visibility
.extern stage2_main              // Declare external C entry point symbol
.extern __bss_start              // Declare external symbol for BSS start address
.extern __bss_end                // Declare external symbol for BSS end address

_start:
    // 1. Initialize System Stack Pointer (SP)
    ldr x0, =0x4007F000          // Load top physical address of dedicated bootloader stack into X0
    mov sp, x0                   // Set Stack Pointer (SP) register (stack grows downward)

    // 2. Zero-initialize BSS Section Memory Area
    ldr x0, =__bss_start          // Load physical base address of BSS section into register X0
    ldr x1, =__bss_end            // Load physical end address of BSS section into register X1

.clear_bss:
    cmp x0, x1                   // Compare current pointer (X0) with end address boundary (X1)
    b.ge .call_stage2            // Branch to stage2 execution if end of BSS area is reached
    str xzr, [x0], #8            // Write 64-bit zero register (XZR) into [X0] and post-increment X0 by 8
    b .clear_bss                 // Repeat loop until entire BSS memory section is cleared

.call_stage2:
    // 3. Transfer Control to High-Level C Bootloader Stage
    bl stage2_main               // Execute Branch-with-Link to C function entry point

.hang:
    wfi                          // Execute Wait For Interrupt instruction to conserve processor power
    b .hang                      // Trap processor in an infinite fallback execution loop