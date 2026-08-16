/* File: ./src/kernel/linker_riscv64.ld */
/* ============================================================================== */
/* jOS Kernel Linker Script                                                       */
/* Target:  RISC-V 64 Architecture (ELF64 Little-Endian)                          */
/* Description: Defines the memory layout and entry point for the RISC-V kernel.  */
/* ============================================================================== */

/* ============================================================================== */
/* 1. ENTRY POINT & FORMAT                                                        */
/* ============================================================================== */

/* Specifies the main entry point of the kernel. The bootloader jumps here. */
ENTRY(_start)

/* Explicitly enforces a 64-bit Little-Endian ELF output, preventing execution errors. */
OUTPUT_FORMAT(elf64-littleriscv)
OUTPUT_ARCH(riscv)

/* ============================================================================== */
/* 2. MEMORY LAYOUT                                                               */
/* ============================================================================== */

SECTIONS
{
    /* Sets the starting physical memory address for the kernel (QEMU virt RAM base + 2MB offset). */
    . = 0x80200000;

    /* Executable code section. Aligned to a standard 4KB page boundary. */
    .text : ALIGN(0x1000)
    {
        *(.text.prologue)
        *(.text)
        *(.text.*)
    }

    /* Read-only data section. */
    .rodata : ALIGN(0x1000)
    {
        *(.rodata)
        *(.rodata.*)
    }

    /* Initialized read/write data section. */
    .data : ALIGN(0x1000)
    {
        *(.data)
        *(.data.*)
    }

    /* Uninitialized read/write data section. */
    /* The bootloader or kernel initialization must zero this memory before use. */
    .bss : ALIGN(0x1000)
    {
        __bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        __bss_end = .;
    }

/* ============================================================================== */
/* 3. DISCARDED METADATA                                                          */
/* ============================================================================== */

    /* Removes compiler-generated metadata unnecessary for a bare-metal kernel. */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.note.gnu.build-id)
        *(.comment)
    }

    _end = .;
}