// File: ./src/boot/riscv64/stage1.s
// ==============================================================================
// jOS Stage 1 Bootloader Entry Point (RISC-V 64)
// Target:      RISC-V 64-bit (RV64 / QEMU 'virt' Platform)
// Description: Low-level assembly entry point; preserves hart ID and DTB pointer,
//              initializes stack pointer, zero-clears BSS memory region, and
//              calls stage2_main C entry.
// ==============================================================================

.section .text.prologue          // Place assembly prologue in dedicated start section
.global _start                   // Export _start entry symbol for linker visibility
.extern stage2_main              // Declare external C entry point symbol
.extern __bss_start              // Declare external symbol for BSS start address
.extern __bss_end                // Declare external symbol for BSS end address
.extern _stack_top               // Declare external symbol for linker-defined stack top

_start:
    // 1. Preserve Boot Arguments & Initialize System Stack Pointer (SP)
    mv s0, a0                    // Save boot hart ID passed by firmware/QEMU in A0
    mv s1, a1                    // Save FDT/DTB physical address passed in A1
    la sp, _stack_top            // Load top physical address of linker-defined stack (16-byte aligned)

    // 2. Zero-initialize BSS Section Memory Area
    la t0, __bss_start           // Load physical base address of BSS section into temporary register T0
    la t1, __bss_end             // Load physical end address of BSS section into temporary register T1

.clear_bss:
    bgeu t0, t1, .call_stage2    // Branch to stage2 if T0 >= T1 (unsigned address comparison)
    sd zero, 0(t0)               // Store 64-bit zero register (ZERO) into memory address at [T0]
    addi t0, t0, 8               // Increment current pointer (T0) by 8 bytes
    j .clear_bss                 // Jump back to repeat BSS clearing loop

.call_stage2:
    // 3. Transfer Control to High-Level C Bootloader Stage
    mv a0, s0                    // Pass preserved hart ID as 1st argument in A0
    mv a1, s1                    // Pass preserved DTB physical address as 2nd argument in A1
    jal stage2_main              // Jump and Link to C function entry point

.hang:
    wfi                          // Execute Wait For Interrupt instruction to conserve processor power
    j .hang                      // Trap processor in an infinite fallback execution loop